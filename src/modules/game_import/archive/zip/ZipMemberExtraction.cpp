#include "ZipDetail.h"

#include <algorithm>

namespace kiki::native::zip::detail {
bool memberOffset(const Reader &reader, const Member &member,
                  std::uint64_t *offset, std::wstring *error) {
    if ((member.flags & 1) || (member.method != 0 && member.method != 8)) {
        setError(error, L"The ZIP member is encrypted or uses unsupported compression.");
        return false;
    }
    if (member.localOffset > reader.size() || member.compressed > reader.size()) {
        setError(error, L"A ZIP member is outside the archive.");
        return false;
    }
    std::array<std::uint8_t, 30> local{};
    if (!reader.read(member.localOffset, local.data(), local.size(), error))
        return false;
    if (u32(local.data()) != 0x04034b50 ||
        u16(local.data() + 6) != member.flags ||
        u16(local.data() + 8) != member.method) {
        setError(error, L"A ZIP member's local header is inconsistent.");
        return false;
    }
    const std::uint64_t dataOffset = member.localOffset + local.size() +
        u16(local.data() + 26) + u16(local.data() + 28);
    if (dataOffset < member.localOffset || dataOffset > reader.size() ||
        member.compressed > reader.size() - dataOffset) {
        setError(error, L"A ZIP member's data is outside the archive.");
        return false;
    }
    *offset = dataOffset;
    return true;
}

namespace {
bool expandMember(const Reader &reader, const Member &member,
                  Output *output, std::wstring *error) {
    std::uint64_t dataOffset = 0;
    if (!memberOffset(reader, member, &dataOffset, error)) return false;
    bool ok = true;
    if (member.method == 0) {
        if (member.compressed != member.uncompressed) {
            setError(error, L"A stored ZIP member has inconsistent sizes.");
            ok = false;
        }
        std::array<std::uint8_t, 65536> buffer{};
        for (std::uint64_t position = 0; ok && position < member.compressed;) {
            const std::size_t amount = static_cast<std::size_t>(
                std::min<std::uint64_t>(buffer.size(),
                                        member.compressed - position));
            ok = reader.read(dataOffset + position, buffer.data(), amount,
                             error);
            for (std::size_t index = 0; ok && index < amount; ++index)
                ok = output->emit(buffer[index], error);
            position += amount;
        }
    } else {
        ok = inflate(reader, dataOffset, member.compressed, output, error);
    }
    return ok && output->finish(member.uncompressed, member.crc, error);
}

}  // namespace

bool streamMember(const Reader &reader, const Member &member,
                  const ByteSink &sink, std::wstring *error) {
    if (!sink) return false;
    Output output;
    output.open(sink, member.uncompressed);
    return expandMember(reader, member, &output, error);
}

bool extractMember(const Reader &reader, const Member &member,
                   const std::wstring &outputPath, std::wstring *error) {
    Output output;
    const std::wstring nativeOutput = nativePath(outputPath);
    if (!output.open(nativeOutput, member.uncompressed, error)) return false;
    const bool ok = expandMember(reader, member, &output, error);
    if (!ok) {
        output.close();
        io::removeFile(nativeOutput);
    }
    return ok;
}

}  // namespace kiki::native::zip::detail

namespace kiki::native::zip {

bool readSingleMember(std::string_view archive, const std::string &memberName,
                      std::uint64_t maximumExpandedBytes, std::string *output,
                      std::wstring *error) {
    if (!output || memberName.empty()) {
        detail::setError(error, L"The ZIP member to read is unnamed or has no output.");
        return false;
    }
    detail::Reader reader(archive);
    std::vector<detail::Member> members;
    if (!detail::readMembers(reader, &members, error)) return false;
    if (members.size() != 1 || members.front().name != memberName ||
        memberName.back() == '/') {
        detail::setError(error, L"The ZIP must contain exactly the requested member.");
        return false;
    }
    const auto &member = members.front();
    std::string verified;
    if (member.uncompressed > maximumExpandedBytes ||
        member.uncompressed > verified.max_size()) {
        detail::setError(error, L"The ZIP member exceeds its memory expansion limit.");
        return false;
    }
    detail::Output expanded;
    expanded.open(&verified, member.uncompressed);
    if (!detail::expandMember(reader, member, &expanded, error)) return false;
    *output = std::move(verified);
    if (error) error->clear();
    return true;
}

bool extractNamedMember(const std::wstring &archivePath,
                        const std::string &memberName,
                        const std::wstring &outputPath,
                        std::wstring *error) {
    if (memberName.empty() || outputPath.empty()) {
        detail::setError(error, L"The ZIP member to extract is unnamed.");
        return false;
    }
    detail::Reader reader;
    std::vector<detail::Member> members;
    if (!reader.open(archivePath, error) ||
        !detail::readMembers(reader, &members, error))
        return false;
    for (const detail::Member &member : members) {
        if (member.name != memberName) continue;
        if (member.name.back() == '/') {
            detail::setError(error, L"The requested ZIP member is a folder.");
            return false;
        }
        return detail::extractMember(reader, member, outputPath, error);
    }
    detail::setError(error, L"The ZIP does not contain the requested member.");
    return false;
}

}  // namespace kiki::native::zip
