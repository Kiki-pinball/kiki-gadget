#include "ZipDetail.h"

#include <algorithm>
#include <array>
#include <cctype>

namespace kiki::native::zip::detail {

bool importImageName(const std::string &name) {
    if (name.empty() || name.back() == '/' ||
        name.find('\0') != std::string::npos)
        return false;
    std::string normalized = name;
    std::replace(normalized.begin(), normalized.end(), '\\', '/');
    std::size_t start = 0;
    while (start <= normalized.size()) {
        const std::size_t end = normalized.find('/', start);
        const std::string part = normalized.substr(
            start, end == std::string::npos ? std::string::npos : end - start);
        if (part == "__MACOSX") return false;
        if (end == std::string::npos) {
            if (part.rfind("._", 0) == 0) return false;
            break;
        }
        start = end + 1;
    }
    std::transform(normalized.begin(), normalized.end(), normalized.begin(),
                   [](unsigned char character) {
                       return static_cast<char>(std::tolower(character));
                   });
    return (normalized.size() > 4 &&
            normalized.compare(normalized.size() - 4, 4, ".raw") == 0) ||
           (normalized.size() > 4 &&
            normalized.compare(normalized.size() - 4, 4, ".iso") == 0);
}

namespace {

bool zip64Values(const std::uint8_t *extra, std::size_t bytes,
                 bool needUncompressed, bool needCompressed, bool needOffset,
                 Member *member, std::wstring *error) {
    for (std::size_t cursor = 0; cursor + 4 <= bytes;) {
        const std::uint16_t kind = u16(extra + cursor);
        const std::size_t length = u16(extra + cursor + 2);
        cursor += 4;
        if (length > bytes - cursor) break;
        if (kind == 0x0001) {
            std::size_t position = cursor;
            const auto take = [&](std::uint64_t *value) {
                if (position + 8 > cursor + length) return false;
                *value = u64(extra + position);
                position += 8;
                return true;
            };
            if ((needUncompressed && !take(&member->uncompressed)) ||
                (needCompressed && !take(&member->compressed)) ||
                (needOffset && !take(&member->localOffset))) {
                setError(error,
                         L"A ZIP64 member has incomplete size metadata.");
                return false;
            }
            return true;
        }
        cursor += length;
    }
    if (needUncompressed || needCompressed || needOffset) {
        setError(error, L"A ZIP64 member is missing its extended sizes.");
        return false;
    }
    return true;
}

}  // namespace

bool readMembers(const Reader &reader, std::vector<Member> *members,
                 std::wstring *error) {
    members->clear();
    const std::size_t tailBytes = static_cast<std::size_t>(
        std::min<std::uint64_t>(reader.size(), 65557));
    if (tailBytes < 22) {
        setError(error, L"The file is too small to be a ZIP archive.");
        return false;
    }
    std::vector<std::uint8_t> tail(tailBytes);
    if (!reader.read(reader.size() - tailBytes, tail.data(), tail.size(), error))
        return false;
    std::size_t eocd = std::string::npos;
    for (std::size_t offset = tail.size() - 22 + 1; offset-- > 0;)
        if (u32(tail.data() + offset) == 0x06054b50 &&
            offset + 22 + u16(tail.data() + offset + 20) == tail.size()) {
            eocd = offset;
            break;
        }
    if (eocd == std::string::npos) {
        setError(error, L"The archive has no valid ZIP end record.");
        return false;
    }
    const std::uint64_t eocdAbsolute = reader.size() - tailBytes + eocd;
    std::uint64_t entryCount = u16(tail.data() + eocd + 10);
    std::uint64_t centralBytes = u32(tail.data() + eocd + 12);
    std::uint64_t centralOffset = u32(tail.data() + eocd + 16);
    if (u16(tail.data() + eocd + 4) || u16(tail.data() + eocd + 6)) {
        setError(error, L"Multi-disk ZIP archives are not supported.");
        return false;
    }
    if (entryCount == 0xffff || centralBytes == 0xffffffffULL ||
        centralOffset == 0xffffffffULL) {
        if (eocdAbsolute < 20) {
            setError(error, L"The ZIP64 locator is missing.");
            return false;
        }
        std::array<std::uint8_t, 20> locator{};
        if (!reader.read(eocdAbsolute - 20, locator.data(), locator.size(),
                         error))
            return false;
        if (u32(locator.data()) != 0x07064b50 || u32(locator.data() + 4) ||
            u32(locator.data() + 16) != 1) {
            setError(error, L"The ZIP64 locator is invalid or multi-disk.");
            return false;
        }
        const std::uint64_t recordOffset = u64(locator.data() + 8);
        std::array<std::uint8_t, 56> record{};
        if (!reader.read(recordOffset, record.data(), record.size(), error))
            return false;
        if (u32(record.data()) != 0x06064b50 || u64(record.data() + 4) < 44 ||
            u32(record.data() + 16) || u32(record.data() + 20)) {
            setError(error,
                     L"The ZIP64 end record is invalid or multi-disk.");
            return false;
        }
        entryCount = u64(record.data() + 32);
        centralBytes = u64(record.data() + 40);
        centralOffset = u64(record.data() + 48);
    }
    if (entryCount > 1000000 || centralBytes > 512ULL * 1024 * 1024 ||
        centralOffset > reader.size() ||
        centralBytes > reader.size() - centralOffset) {
        setError(error,
                 L"The ZIP central directory exceeds its safety limits.");
        return false;
    }
    std::vector<std::uint8_t> central(
        static_cast<std::size_t>(centralBytes));
    if (!reader.read(centralOffset, central.data(), central.size(), error))
        return false;
    std::size_t cursor = 0;
    for (std::uint64_t index = 0; index < entryCount; ++index) {
        if (cursor + 46 > central.size() ||
            u32(central.data() + cursor) != 0x02014b50) {
            setError(error, L"The ZIP central directory is truncated.");
            return false;
        }
        const std::uint8_t *record = central.data() + cursor;
        const std::size_t nameBytes = u16(record + 28);
        const std::size_t extraBytes = u16(record + 30);
        const std::size_t commentBytes = u16(record + 32);
        const std::size_t recordBytes =
            46 + nameBytes + extraBytes + commentBytes;
        if (recordBytes > central.size() - cursor) {
            setError(error, L"A ZIP member record is truncated (record " +
                                std::to_wstring(recordBytes) + L", remaining " +
                                std::to_wstring(central.size() - cursor) + L").");
            return false;
        }
        Member member;
        member.flags = u16(record + 8);
        member.method = u16(record + 10);
        member.crc = u32(record + 16);
        member.compressed = u32(record + 20);
        member.uncompressed = u32(record + 24);
        member.localOffset = u32(record + 42);
        member.centralOffset = centralOffset + cursor;
        member.madeBy = u16(record + 4);
        member.external = u32(record + 38);
        member.name.assign(reinterpret_cast<const char *>(record + 46),
                           nameBytes);
        const bool needUncompressed = member.uncompressed == 0xffffffffULL;
        const bool needCompressed = member.compressed == 0xffffffffULL;
        const bool needOffset = member.localOffset == 0xffffffffULL;
        if (!zip64Values(record + 46 + nameBytes, extraBytes,
                         needUncompressed, needCompressed, needOffset,
                         &member, error))
            return false;
        members->push_back(std::move(member));
        cursor += recordBytes;
    }
    return true;
}

bool findImportMember(const Reader &reader, const std::string &requested,
                      Member *selected, std::wstring *error) {
    std::vector<Member> parsed;
    if (!readMembers(reader, &parsed, error)) return false;
    std::vector<Member> eligible;
    for (Member &member : parsed)
        if (importImageName(member.name) &&
            (requested.empty() || member.name == requested))
            eligible.push_back(std::move(member));
    if (eligible.empty()) {
        setError(error, requested.empty()
            ? L"The ZIP contains no .raw or .iso image member."
            : L"The requested ZIP image member is not eligible.");
        return false;
    }
    if (eligible.size() != 1) {
        setError(error, requested.empty()
            ? L"The ZIP contains multiple disk images; select one explicitly."
            : L"The requested ZIP image member occurs more than once.");
        return false;
    }
    *selected = std::move(eligible.front());
    if (selected->flags & 1) {
        setError(error, L"Encrypted ZIP members are not supported.");
        return false;
    }
    if (selected->method != 0 && selected->method != 8) {
        setError(
            error,
            L"The raw image uses an unsupported ZIP compression method.");
        return false;
    }
    return true;
}

}  // namespace kiki::native::zip::detail
