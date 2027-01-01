#include "FatDetail.h"

#include <array>
#include <limits>

namespace kiki::native::fat::detail {

std::uint16_t u16(const std::uint8_t *bytes) {
    return static_cast<std::uint16_t>(bytes[0] | bytes[1] << 8);
}

std::uint32_t u32(const std::uint8_t *bytes) {
    return static_cast<std::uint32_t>(bytes[0]) |
           static_cast<std::uint32_t>(bytes[1]) << 8 |
           static_cast<std::uint32_t>(bytes[2]) << 16 |
           static_cast<std::uint32_t>(bytes[3]) << 24;
}

void setError(std::wstring *out, const std::wstring &message) {
    if (out) *out = message;
}

bool Reader::open(const image::CardSource &path, std::uint64_t offset,
                  std::uint64_t bytes, std::wstring *error) {
    if (!file_.open(path)) {
        setError(error, L"Cannot open FAT image: " + io::lastError());
        return false;
    }
    if (offset > file_.size() || bytes > file_.size() - offset) {
        setError(error, L"The FAT partition is outside the image.");
        return false;
    }
    offset_ = offset;
    bytes_ = bytes;
    return true;
}

bool Reader::read(std::uint64_t offset, void *output, std::size_t bytes,
                  std::wstring *error) const {
    if (offset > bytes_ || bytes > bytes_ - offset) {
        setError(error, L"A FAT structure points outside its partition.");
        return false;
    }
    if (file_.read(offset_ + offset, output, bytes)) return true;
    setError(error, L"Cannot read the FAT partition: " + io::lastError());
    return false;
}

bool FileSystem::open(const image::CardSource &path, std::uint64_t offset,
                      std::uint64_t bytes, std::wstring *error) {
    if (!reader_.open(path, offset, bytes, error)) return false;
    std::array<std::uint8_t, 512> boot{};
    if (!reader_.read(0, boot.data(), boot.size(), error)) return false;
    bytesPerSector_ = u16(boot.data() + 11);
    sectorsPerCluster_ = boot[13];
    reservedSectors_ = u16(boot.data() + 14);
    fatCount_ = boot[16];
    rootEntries_ = u16(boot.data() + 17);
    const std::uint32_t total = u16(boot.data() + 19)
        ? u16(boot.data() + 19) : u32(boot.data() + 32);
    sectorsPerFat_ = u16(boot.data() + 22)
        ? u16(boot.data() + 22) : u32(boot.data() + 36);
    if (!bytesPerSector_ || bytesPerSector_ > 4096 ||
        (bytesPerSector_ & (bytesPerSector_ - 1)) || !sectorsPerCluster_ ||
        (sectorsPerCluster_ & (sectorsPerCluster_ - 1)) ||
        !reservedSectors_ || !fatCount_ || !sectorsPerFat_) {
        setError(error, L"The FAT boot-sector geometry is invalid.");
        return false;
    }
    rootDirectorySectors_ =
        (static_cast<std::uint64_t>(rootEntries_) * 32 + bytesPerSector_ - 1) /
        bytesPerSector_;
    dataStartSector_ = reservedSectors_ +
        static_cast<std::uint64_t>(fatCount_) * sectorsPerFat_ + rootDirectorySectors_;
    if (total <= dataStartSector_ ||
        static_cast<std::uint64_t>(total) * bytesPerSector_ > bytes) {
        setError(error, L"The FAT boot-sector geometry is invalid.");
        return false;
    }
    const std::uint64_t clusters =
        (total - dataStartSector_) / sectorsPerCluster_;
    bits_ = clusters < 4085 ? 12 : (clusters < 65525 ? 16 : 32);
    clusterCount_ = clusters;
    rootCluster_ = bits_ == 32 ? u32(boot.data() + 44) : 0;
    const std::uint64_t fatBytes =
        static_cast<std::uint64_t>(sectorsPerFat_) * bytesPerSector_;
    if (fatBytes > 64 * 1024 * 1024) {
        setError(error, L"The FAT allocation table exceeds its safety limit.");
        return false;
    }
    const std::uint64_t requiredFatBytes = bits_ == 12
        ? ((clusters + 2) * 3 + 1) / 2
        : (clusters + 2) * (bits_ / 8);
    if (requiredFatBytes > fatBytes ||
        (bits_ == 32 &&
         (rootCluster_ < 2 || rootCluster_ >= clusterCount_ + 2))) {
        setError(error,
                 L"The FAT allocation table geometry is inconsistent.");
        return false;
    }
    fat_.resize(static_cast<std::size_t>(fatBytes));
    return reader_.read(
        static_cast<std::uint64_t>(reservedSectors_) * bytesPerSector_,
        fat_.data(), fat_.size(), error);
}

}  // namespace kiki::native::fat::detail
