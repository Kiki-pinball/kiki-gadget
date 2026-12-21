#include "PackageDetail.h"

#include <algorithm>

namespace kiki::native::package {

bool parseSidx(const std::vector<std::uint8_t> &bytes, SidxHeader *header,
               std::vector<SidxRecord> *records, std::wstring *error) {
    if (!header) return false;
    *header = {};
    if (records) records->clear();
    if (bytes.size() < 56 ||
        std::string_view(reinterpret_cast<const char *>(bytes.data()), 4) !=
            "SIDX") {
        detail::setError(error, L"The selected file is not a SIDX index.");
        return false;
    }
    size_t body = 8;
    std::uint64_t bodyBytes = detail::u32(bytes.data() + 4);
    if (bodyBytes == 0xffffffffULL) {
        if (bytes.size() < 64) return false;
        bodyBytes = detail::u64(bytes.data() + 8);
        body += 8;
    }
    if (bodyBytes < 48 || bodyBytes > bytes.size() - body) {
        detail::setError(error, L"The SIDX header is truncated.");
        return false;
    }
    header->sdatOffset = body + bodyBytes + 8;
    const std::uint8_t *fixed = bytes.data() + body;
    size_t nameBytes = 0;
    while (nameBytes < 28 && fixed[nameBytes]) ++nameBytes;
    header->name.assign(reinterpret_cast<const char *>(fixed), nameBytes);
    if (!detail::validUtf8(header->name)) {
        detail::setError(error, L"The SIDX package name is invalid.");
        return false;
    }
    header->version = std::to_string(fixed[32]) + "." +
        std::to_string(fixed[33]) + "." + std::to_string(fixed[34]);
    switch (fixed[35]) {
        case 1: header->packageType = "SPIKE1"; break;
        case 2: header->packageType = "GAME"; break;
        case 3: header->packageType = "SPIKE2"; break;
        default:
            header->packageType = "UNKNOWN(" +
                                  std::to_string(fixed[35]) + ")";
            break;
    }
    header->count = detail::u32(fixed + 40);
    // Identification needs only the GAME header. File records are for
    // explicit diagnostics and conversion checks.
    if (!records) return true;
    size_t cursor = body + 48;
    const size_t bodyEnd = body + static_cast<size_t>(bodyBytes);
    std::vector<std::uint8_t> strings;
    bool ended = false;
    while (cursor + 8 <= bodyEnd) {
        const std::string_view tag(
            reinterpret_cast<const char *>(bytes.data() + cursor), 4);
        const size_t length = detail::u32(bytes.data() + cursor + 4);
        cursor += 8;
        if (length > bodyEnd - cursor) {
            detail::setError(error, L"A SIDX chunk is truncated.");
            return false;
        }
        const std::uint8_t *chunk = bytes.data() + cursor;
        if (tag == "SZ64") {
            if (length < 8) return false;
            header->totalSize = detail::u64(chunk);
            header->hasTotalSize = true;
        } else if (tag == "STRS") {
            strings.assign(chunk, chunk + length);
        } else if (tag == "FI64" || tag == "FINF") {
            const size_t prefix = tag == "FI64" ? 32 : 16;
            if (length < prefix + 41 || strings.empty()) {
                detail::setError(error, L"A SIDX file record is invalid.");
                return false;
            }
            const std::uint64_t nameOffset =
                tag == "FI64" ? detail::u64(chunk) : detail::u32(chunk);
            if (nameOffset >= strings.size()) return false;
            const auto begin = strings.begin() +
                               static_cast<size_t>(nameOffset);
            const auto end = std::find(begin, strings.end(), 0);
            if (end == strings.end()) return false;
            SidxRecord record;
            record.path.assign(begin, end);
            if (!detail::validUtf8(record.path)) return false;
            record.size = tag == "FI64" ? detail::u64(chunk + 8)
                                         : detail::u32(chunk + 4);
            record.offset = tag == "FI64" ? detail::u64(chunk + 16)
                                           : detail::u32(chunk + 8);
            record.permissions = detail::u16(chunk + prefix);
            record.uid = detail::u16(chunk + prefix + 2);
            record.md5 = detail::hex(chunk + prefix + 25, 16);
            records->push_back(std::move(record));
        } else if (tag == "FEND") {
            ended = true;
            break;
        }
        cursor += length;
    }
    if (!ended) {
        detail::setError(error, L"The SIDX index has no end marker.");
        return false;
    }
    return true;
}

}  // namespace kiki::native::package
