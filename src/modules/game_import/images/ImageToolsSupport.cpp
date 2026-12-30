#include "ImageToolsDetail.h"

#include "../package/SidxIdentity.h"
#include "../../../platform/windows/PortableEnvironment.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <iomanip>
#include <sstream>

namespace fs = std::filesystem;

namespace kiki::native::imagetools::detail {

void setError(std::wstring *out, const std::wstring &message) {
    if (out) *out = message;
}

std::wstring makeAbsolute(const std::wstring &path) {
    if (path.empty()) return path;
    // UNC paths (\\server\share) are already absolute; don't try to make them absolute again
    if (path.size() >= 2 && path[0] == L'\\' && path[1] == L'\\') {
        return fs::path(path).lexically_normal().wstring();
    }
    std::error_code failure;
    fs::path result = fs::absolute(path, failure).lexically_normal();
    return failure ? path : result.wstring();
}

const image::Partition *partition(const image::Inventory &inventory,
                                  unsigned number) {
    const auto found = std::find_if(
        inventory.partitions.begin(), inventory.partitions.end(),
        [&](const auto &candidate) { return candidate.number == number; });
    return found == inventory.partitions.end() ? nullptr : &*found;
}

std::uint64_t offset(const image::Partition &value) {
    return value.firstLba * 512;
}

std::uint64_t bytes(const image::Partition &value) {
    return value.sectorCount * 512;
}

bool inspect(const std::wstring &path, image::Inventory *inventory,
             std::wstring *error) {
    return image::inspectRawImage(path, inventory, error);
}

bool endsWith(std::string value, const char *suffix) {
    const std::size_t count = std::char_traits<char>::length(suffix);
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char character) {
                       return static_cast<char>(std::tolower(character));
                   });
    return value.size() >= count &&
           value.compare(value.size() - count, count, suffix) == 0;
}

bool findGamePartition(const std::wstring &path,
                       const image::Inventory &inventory,
                       const image::Partition **selected,
                       std::wstring *error) {
    *selected = nullptr;
    for (const image::Partition &candidate : inventory.partitions) {
        if (candidate.fileSystem != image::FileSystem::Ext) continue;
        std::vector<std::string> roots;
        if (!ext::rootEntries(path, offset(candidate), bytes(candidate), &roots,
                              nullptr))
            continue;
        for (const std::string &root : roots)
            if (ext::pathExists(path, offset(candidate), bytes(candidate),
                                "/" + root + "/game", false, nullptr)) {
                if (*selected) {
                    setError(
                        error,
                        L"More than one partition contains a game executable.");
                    return false;
                }
                *selected = &candidate;
                break;
            }
    }
    if (!*selected) {
        setError(error,
                 L"No plaintext ext partition contains a game executable.");
        return false;
    }
    return true;
}

bool loadIndex(const std::wstring &path, LoadedIndex *result,
               std::wstring *error) {
    image::Inventory inventory;
    const image::Partition *gamePartition = nullptr;
    if (!inspect(path, &inventory, error) ||
        !findGamePartition(path, inventory, &gamePartition, error))
        return false;
    result->gamePartition = *gamePartition;
    ExtPartitionAccess access;
    access.imagePath = &path;
    access.offset = offset(result->gamePartition);
    access.bytes = bytes(result->gamePartition);
    return loadIndexFrom(access, result, error);
}

bool loadIndexFrom(const ExtPartitionAccess &access, LoadedIndex *result,
                   std::wstring *error, bool headerOnly) {
    std::vector<ext::ListEntry> entries;
    if (!(access.source
              ? ext::list(*access.source, "/spk/index", false, &entries, error)
              : ext::list(*access.imagePath, access.offset, access.bytes,
                          "/spk/index", false, &entries, error)))
        return false;
    std::vector<std::string> indexes;
    for (const auto &entry : entries)
        if (entry.kind == 'f') indexes.push_back(entry.name);
    std::string name, reason;
    if (!package::selectGameIndex(indexes, &name, &reason)) {
        setError(error, wide(reason));
        return false;
    }
    const auto selected = std::find_if(entries.begin(), entries.end(),
        [&](const auto &entry) { return entry.name == name; });
    if (selected == entries.end() || selected->size > 16 * 1024 * 1024) {
        setError(error, L"The game index is unreadable or too large: " + wide(name));
        return false;
    }
    std::vector<std::uint8_t> raw;
    if (!(access.source
              ? ext::readFile(*access.source, selected->path, &raw, error)
              : ext::readFile(*access.imagePath, access.offset, access.bytes,
                              selected->path, &raw, error)) ||
        !package::parseSidx(raw, &result->header, headerOnly ? nullptr : &result->records, error))
        return false;
    result->name = selected->name;
    return true;
}

namespace {

std::wstring permissions(std::uint16_t mode) {
    std::wstring result;
    const std::uint16_t kind = mode & 0xf000;
    result.push_back(kind == 0x4000 ? L'd' : kind == 0xa000 ? L'l' : L'-');
    for (int shift : {6, 3, 0}) {
        const unsigned value = (mode >> shift) & 7;
        result.push_back(value & 4 ? L'r' : L'-');
        result.push_back(value & 2 ? L'w' : L'-');
        result.push_back(value & 1 ? L'x' : L'-');
    }
    return result;
}

}  // namespace

std::wstring renderIndex(
    const std::string &name, const package::SidxHeader &header,
    const std::vector<package::SidxRecord> &records) {
    std::wostringstream text;
    text << L"# index: " << wide(name) << L"\r\n# "
         << wide(header.name) << L" code='' version="
         << wide(header.version) << L" type="
         << wide(header.packageType) << L" files="
         << header.count << L" total="
         << (header.hasTotalSize ? std::to_wstring(header.totalSize)
                                 : L"unknown")
         << L"\r\n";
    for (const auto &record : records) {
        text << permissions(record.permissions) << L' ' << std::setw(5)
             << record.uid << L' ' << std::setw(12) << record.size << L"  0x"
             << std::hex << std::setw(11) << std::setfill(L'0') << record.offset
             << std::dec << std::setfill(L' ') << L"  " << wide(record.md5)
             << L"  " << wide(record.path) << L"\r\n";
    }
    return text.str();
}

bool safeStage(const std::filesystem::path &stage,
               const std::filesystem::path &parent) {
    return stage.parent_path() == parent &&
           stage.filename().wstring().rfind(L".kiki-dump-", 0) == 0;
}

}  // namespace kiki::native::imagetools::detail
