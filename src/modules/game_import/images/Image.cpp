#include "platform/ImportFile.h"
#include "Image.h"

#include <array>
#include <cstring>
#include <limits>
#include <set>

namespace kiki::native::image {
namespace {

std::uint32_t little32(const std::uint8_t *bytes) {
    return static_cast<std::uint32_t>(bytes[0]) |
           static_cast<std::uint32_t>(bytes[1]) << 8 |
           static_cast<std::uint32_t>(bytes[2]) << 16 |
           static_cast<std::uint32_t>(bytes[3]) << 24;
}

FileSystem identify(const CardReader &file, const Partition &partition) {
    const std::uint64_t offset = partition.firstLba * 512;
    std::array<std::uint8_t, 512> boot{};
    if (!file.read(offset, boot.data(), boot.size()))
        return FileSystem::Unknown;
    const std::array<std::uint8_t, 6> luks{{'L', 'U', 'K', 'S', 0xba, 0xbe}};
    if (std::equal(luks.begin(), luks.end(), boot.begin()))
        return FileSystem::Luks2;
    if ((partition.type == 0x01 || partition.type == 0x04 ||
         partition.type == 0x06 || partition.type == 0x0b ||
         partition.type == 0x0c || partition.type == 0x0e) &&
        boot[510] == 0x55 && boot[511] == 0xaa)
        return FileSystem::Fat;
    std::array<std::uint8_t, 2> extMagic{};
    if (file.read(offset + 1024 + 56, extMagic.data(), extMagic.size()) &&
        extMagic[0] == 0x53 && extMagic[1] == 0xef)
        return FileSystem::Ext;
    return FileSystem::Unknown;
}

bool extendedType(std::uint8_t type) {
    return type == 0x05 || type == 0x0f || type == 0x85;
}

/* A factory card dumped a sector or two short still holds every filesystem
 * that matters: the Spike 1 Ghostbusters 1.17 image ends one sector before
 * its extended container claims to, and Kiki's Python extractor reads it
 * without any bounds check. A partition that starts inside the image is
 * kept and clamped to the image end, remembering how much is missing; only
 * a partition that starts past the end is rejected. */
bool clampToImage(Partition *partition, std::uint64_t imageSectors) {
    if (partition->firstLba >= imageSectors) return false;
    const std::uint64_t available = imageSectors - partition->firstLba;
    if (partition->sectorCount > available) {
        partition->missingSectors = partition->sectorCount - available;
        partition->sectorCount = available;
    }
    return true;
}

bool readTable(const CardReader &file, std::uint64_t lba,
               std::array<std::uint8_t, 512> *sector) {
    return lba <= std::numeric_limits<std::uint64_t>::max() / 512 &&
        file.read(lba * 512, sector->data(), sector->size()) &&
        (*sector)[510] == 0x55 && (*sector)[511] == 0xaa;
}

}  // namespace

const wchar_t *fileSystemName(FileSystem fileSystem) {
    switch (fileSystem) {
        case FileSystem::Fat: return L"FAT";
        case FileSystem::Ext: return L"ext";
        case FileSystem::Luks2: return L"LUKS2";
        default: return L"unknown";
    }
}

bool inspectRawImage(const CardSource &path, Inventory *inventory,
                     std::wstring *error) {
    if (!inventory) return false;
    *inventory = {};
    CardReader file;
    if (!file.open(path)) {
        if (error) *error = L"Cannot open disk image " + path.path + L": " + io::lastError();
        return false;
    }
    std::array<std::uint8_t, 512> mbr{};
    bool ok = file.size() >= 512 && readTable(file, 0, &mbr);
    if (!ok) {
        if (error) *error = L"The selected file does not contain a valid MBR disk image.";
        return false;
    }
    inventory->imageBytes = file.size();
    const std::uint64_t imageSectors = inventory->imageBytes / 512;
    std::uint64_t extendedBase = 0;
    for (unsigned index = 0; index < 4; ++index) {
        const std::uint8_t *record = mbr.data() + 446 + index * 16;
        Partition partition;
        partition.number = index + 1;
        partition.type = record[4];
        partition.firstLba = little32(record + 8);
        partition.sectorCount = little32(record + 12);
        if (!partition.type || !partition.sectorCount) continue;
        if (!clampToImage(&partition, imageSectors)) {
            if (error)
                *error = L"An MBR partition starts beyond the end of the disk image.";
            *inventory = {};
            return false;
        }
        if (extendedType(partition.type)) extendedBase = partition.firstLba;
        partition.fileSystem = identify(file, partition);
        inventory->encrypted |= partition.fileSystem == FileSystem::Luks2;
        inventory->partitions.push_back(partition);
    }
    if (extendedBase) {
        std::uint64_t current = extendedBase;
        std::set<std::uint64_t> visited;
        unsigned number = 5;
        while (current && visited.insert(current).second &&
               visited.size() <= 128) {
            std::array<std::uint8_t, 512> ebr{};
            if (!readTable(file, current, &ebr)) {
                if (error) *error = L"An extended partition record is invalid.";
                *inventory = {};
                return false;
            }
            std::uint64_t next = 0;
            for (unsigned index = 0; index < 4; ++index) {
                const std::uint8_t *record = ebr.data() + 446 + index * 16;
                const std::uint8_t type = record[4];
                const std::uint64_t relative = little32(record + 8);
                const std::uint64_t count = little32(record + 12);
                if (!type || !count) continue;
                if (extendedType(type)) {
                    if (extendedBase > imageSectors ||
                        relative > imageSectors - extendedBase) {
                        if (error) *error = L"An EBR link points outside the image.";
                        *inventory = {};
                        return false;
                    }
                    next = extendedBase + relative;
                    continue;
                }
                if (current > imageSectors || relative > imageSectors - current) {
                    if (error) *error = L"A logical partition offset is invalid.";
                    *inventory = {};
                    return false;
                }
                Partition partition{number++, type, current + relative, count,
                                    FileSystem::Unknown};
                if (!clampToImage(&partition, imageSectors)) {
                    if (error) *error = L"A logical partition starts beyond the end of the image.";
                    *inventory = {};
                    return false;
                }
                partition.fileSystem = identify(file, partition);
                inventory->encrypted |=
                    partition.fileSystem == FileSystem::Luks2;
                inventory->partitions.push_back(partition);
            }
            current = next;
        }
        if (current) {
            if (error) *error = L"The extended partition chain cycles or is too long.";
            *inventory = {};
            return false;
        }
    }
    if (inventory->partitions.empty()) {
        if (error) *error = L"The MBR contains no primary partitions.";
        return false;
    }
    if (error) error->clear();
    return true;
}

}  // namespace kiki::native::image
