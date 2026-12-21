#include "FatDetail.h"

#include <algorithm>
#include <array>
#include <cwctype>
#include <set>

namespace kiki::native::fat::detail {

bool FileSystem::directory(std::uint32_t cluster,
                           std::vector<Entry> *entries,
                           std::wstring *error) const {
    if (!cluster && bits_ == 32) cluster = rootCluster_;
    std::vector<std::uint8_t> raw;
    if (!directoryBytes(cluster, &raw, error)) return false;
    entries->clear();
    std::vector<std::u16string> longParts;
    for (std::size_t offset = 0; offset + 32 <= raw.size(); offset += 32) {
        const std::uint8_t *record = raw.data() + offset;
        if (record[0] == 0) break;
        if (record[0] == 0xe5) {
            longParts.clear();
            continue;
        }
        if (record[11] == 0x0f) {
            std::u16string part;
            const std::array<std::pair<unsigned, unsigned>, 3> ranges{{
                {1, 10}, {14, 12}, {28, 4}}};
            for (const auto &[start, bytes] : ranges)
                for (unsigned index = 0; index < bytes; index += 2)
                    part.push_back(static_cast<char16_t>(
                        u16(record + start + index)));
            longParts.insert(longParts.begin(), std::move(part));
            continue;
        }
        if (record[11] & 0x08) {
            longParts.clear();
            continue;
        }
        std::wstring name;
        if (!longParts.empty()) {
            std::u16string combined;
            for (const auto &part : longParts) combined += part;
            const std::size_t end = combined.find(u'\0');
            if (end != std::u16string::npos) combined.resize(end);
            if (!utf16Name(combined, &name)) {
                setError(error, L"A FAT long filename is invalid UTF-16.");
                return false;
            }
        } else if (!shortName(record, &name)) {
            setError(error, L"A FAT short filename is invalid.");
            return false;
        }
        longParts.clear();
        if (name == L"." || name == L"..") continue;
        if (!safeName(name)) {
            setError(
                error,
                L"A FAT filename cannot be represented safely on Windows.");
            return false;
        }
        if (io::equalCase(name, L"zimage")) name = L"zImage";
        const std::uint32_t first =
            static_cast<std::uint32_t>(u16(record + 20)) << 16 |
            u16(record + 26);
        entries->push_back({std::move(name), first, u32(record + 28),
                            (record[11] & 0x10) != 0});
    }
    std::sort(entries->begin(), entries->end(),
              [](const Entry &left, const Entry &right) {
                  return std::lexicographical_compare(left.name.begin(), left.name.end(),
                      right.name.begin(), right.name.end(),
                      [](wchar_t a, wchar_t b) { return std::towlower(a) < std::towlower(b); });
              });
    for (std::size_t index = 1; index < entries->size(); ++index)
        if (io::equalCase((*entries)[index - 1].name, (*entries)[index].name)) {
            setError(error, L"The FAT directory has colliding Windows names.");
            return false;
        }
    return true;
}

bool FileSystem::directoryBytes(std::uint32_t cluster,
                                std::vector<std::uint8_t> *bytes,
                                std::wstring *error) const {
    if (!cluster && bits_ != 32) {
        const std::uint64_t sector = reservedSectors_ +
            static_cast<std::uint64_t>(fatCount_) * sectorsPerFat_;
        bytes->resize(static_cast<std::size_t>(rootDirectorySectors_) *
                      bytesPerSector_);
        return reader_.read(sector * bytesPerSector_, bytes->data(),
                            bytes->size(), error);
    }
    std::set<std::uint32_t> visited;
    while (cluster >= 2 && visited.insert(cluster).second) {
        std::vector<std::uint8_t> chunk;
        if (!clusterBytes(cluster, &chunk, error)) return false;
        bytes->insert(bytes->end(), chunk.begin(), chunk.end());
        std::uint32_t following = 0;
        if (!next(cluster, &following)) return true;
        cluster = following;
        if (bytes->size() > 64 * 1024 * 1024) {
            setError(error, L"A FAT directory exceeds its safety limit.");
            return false;
        }
    }
    if (visited.find(cluster) != visited.end()) {
        setError(error, L"A FAT directory cluster chain cycles.");
        return false;
    }
    return true;
}

bool FileSystem::utf16Name(const std::u16string &input,
                           std::wstring *output) {
    output->clear();
    for (std::size_t index = 0; index < input.size(); ++index) {
        const std::uint16_t first = input[index];
        if (first == 0xffff) continue;
        if (first >= 0xd800 && first <= 0xdbff) {
            if (++index >= input.size() || input[index] < 0xdc00 ||
                input[index] > 0xdfff)
                return false;
            const std::uint32_t point = 0x10000 +
                ((first - 0xd800) << 10) + (input[index] - 0xdc00);
#if WCHAR_MAX <= 0xffff
            output->push_back(static_cast<wchar_t>(
                0xd800 + ((point - 0x10000) >> 10)));
            output->push_back(static_cast<wchar_t>(
                0xdc00 + ((point - 0x10000) & 0x3ff)));
#else
            output->push_back(static_cast<wchar_t>(point));
#endif
        } else if (first >= 0xdc00 && first <= 0xdfff) {
            return false;
        } else {
            output->push_back(static_cast<wchar_t>(first));
        }
    }
    return !output->empty();
}

bool FileSystem::shortName(const std::uint8_t *record,
                           std::wstring *output) {
    const auto part = [](const std::uint8_t *bytes, std::size_t count,
                         bool lower, std::wstring *text) {
        for (std::size_t index = 0; index < count && bytes[index] != ' ';
             ++index) {
            if (bytes[index] < 0x20 || bytes[index] >= 0x7f) return false;
            wchar_t character = bytes[index];
            text->push_back(lower ? std::towlower(character) : character);
        }
        return true;
    };
    output->clear();
    if (!part(record, 8, (record[12] & 0x08) != 0, output)) return false;
    std::wstring extension;
    if (!part(record + 8, 3, (record[12] & 0x10) != 0, &extension))
        return false;
    if (!extension.empty()) *output += L"." + extension;
    return !output->empty();
}

bool FileSystem::safeName(const std::wstring &name) {
    if (name.empty() || name == L"." || name == L".." ||
        name.find_first_of(L"<>:\"/\\|?*") != std::wstring::npos ||
        name.back() == L'.' || name.back() == L' ')
        return false;
    std::wstring base = name.substr(0, name.find(L'.'));
    std::transform(base.begin(), base.end(), base.begin(),
                   [](wchar_t value) { return std::towupper(value); });
    static const std::set<std::wstring> reserved{
        L"CON", L"PRN", L"AUX", L"NUL", L"COM1", L"COM2", L"COM3",
        L"COM4", L"COM5", L"COM6", L"COM7", L"COM8", L"COM9",
        L"LPT1", L"LPT2", L"LPT3", L"LPT4", L"LPT5", L"LPT6",
        L"LPT7", L"LPT8", L"LPT9"};
    return reserved.find(base) == reserved.end() &&
        std::none_of(name.begin(), name.end(),
                     [](wchar_t value) { return value < 32; });
}

}  // namespace kiki::native::fat::detail
