#include "FatDetail.h"

#include <algorithm>
#include <set>

namespace kiki::native::fat::detail {

#ifdef _WIN32
bool FileSystem::stream(const Entry &entry, HANDLE output,
                        std::wstring *error) const {
    return stream(
        entry,
        [&](const std::uint8_t *data, std::size_t bytes) {
            DWORD written = 0;
            if (WriteFile(output, data, static_cast<DWORD>(bytes), &written,
                          nullptr) && written == bytes)
                return true;
            setError(error, L"Cannot write an extracted FAT file: " +
                                windowsError(GetLastError()));
            return false;
        },
        error);
}
#endif

bool FileSystem::stream(const Entry &entry, const ByteSink &sink,
                        std::wstring *error) const {
    std::uint64_t left = entry.size;
    if (!left) return true;
    std::set<std::uint32_t> visited;
    std::uint32_t cluster = entry.cluster;
    while (left) {
        if (cluster < 2 || !visited.insert(cluster).second) {
            setError(error, L"A FAT cluster chain cycles or ends early.");
            return false;
        }
        std::vector<std::uint8_t> data;
        if (!clusterBytes(cluster, &data, error)) return false;
        const std::size_t amount = static_cast<std::size_t>(
            std::min<std::uint64_t>(left, data.size()));
        if (!sink(data.data(), amount)) {
            if (error && error->empty())
                *error = L"Reading a FAT file was stopped.";
            return false;
        }
        left -= amount;
        if (!left) break;
        if (!next(cluster, &cluster)) {
            setError(error,
                     L"A FAT cluster chain ends before its file size.");
            return false;
        }
    }
    return true;
}

bool FileSystem::next(std::uint32_t cluster, std::uint32_t *value) const {
    if (bits_ == 12) {
        const std::size_t offset = cluster + cluster / 2;
        if (offset + 2 > fat_.size()) return false;
        std::uint32_t result = u16(fat_.data() + offset);
        result = cluster & 1 ? result >> 4 : result & 0xfff;
        if (result >= 0xff8) return false;
        *value = result;
        return true;
    }
    const std::size_t offset = cluster * (bits_ / 8);
    if (offset + bits_ / 8 > fat_.size()) return false;
    std::uint32_t result = bits_ == 16
        ? u16(fat_.data() + offset)
        : u32(fat_.data() + offset) & 0x0fffffff;
    if (result >= (bits_ == 16 ? 0xfff8U : 0x0ffffff8U)) return false;
    *value = result;
    return true;
}

bool FileSystem::clusterBytes(std::uint32_t cluster,
                              std::vector<std::uint8_t> *bytes,
                              std::wstring *error) const {
    if (cluster < 2 || cluster >= clusterCount_ + 2) {
        setError(error, L"A FAT cluster number is outside the data area.");
        return false;
    }
    const std::uint64_t sector = dataStartSector_ +
        static_cast<std::uint64_t>(cluster - 2) * sectorsPerCluster_;
    const std::size_t amount =
        static_cast<std::size_t>(sectorsPerCluster_) * bytesPerSector_;
    bytes->resize(amount);
    return reader_.read(sector * bytesPerSector_, bytes->data(), amount,
                        error);
}

}  // namespace kiki::native::fat::detail
