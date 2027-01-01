#include "ZipDetail.h"

#include <algorithm>

namespace kiki::native::zip {

using namespace detail;

bool inspectImageMembers(const std::wstring &archivePath,
                         std::vector<ImageMember> *members,
                         std::wstring *error) {
    if (!members) return false;
    members->clear();
    Reader reader;
    std::vector<Member> parsed;
    if (!reader.open(archivePath, error) ||
        !readMembers(reader, &parsed, error))
        return false;
    for (const Member &member : parsed)
        if (importImageName(member.name))
            members->push_back(
                {member.name, member.uncompressed, member.crc, member.method == 0});
    if (error) error->clear();
    return true;
}

bool extractSingleImage(const std::wstring &archivePath,
                        const std::wstring &outputPath,
                        ExtractResult *result, std::wstring *error,
                        const ImageProgress &progress) {
    return extractImageMember(archivePath, {}, outputPath, result, error,
                              progress);
}

bool extractImageMember(const std::wstring &archivePath,
                        const std::string &requestedMember,
                        const std::wstring &outputPath,
                        ExtractResult *result, std::wstring *error,
                        const ImageProgress &progress) {
    std::error_code ec;
    const auto outputFile = io::path(outputPath);
    if (!result || outputPath.empty() || std::filesystem::exists(outputFile, ec) || ec) {
        setError(error,
                 L"The temporary raw-image path must not already exist.");
        return false;
    }
    *result = {};
    Reader reader;
    Member member;
    if (!reader.open(archivePath, error) ||
        !findImportMember(reader, requestedMember, &member, error))
        return false;
    if (member.localOffset > reader.size() || member.compressed > reader.size()) {
        setError(error, L"The selected ZIP member is outside the archive.");
        return false;
    }
    std::array<std::uint8_t, 30> local{};
    if (!reader.read(member.localOffset, local.data(), local.size(), error))
        return false;
    if (u32(local.data()) != 0x04034b50 ||
        u16(local.data() + 6) != member.flags ||
        u16(local.data() + 8) != member.method) {
        setError(error,
                 L"The selected ZIP member's local header is inconsistent.");
        return false;
    }
    const std::uint64_t dataOffset = member.localOffset + local.size() +
        u16(local.data() + 26) + u16(local.data() + 28);
    if (dataOffset < member.localOffset || dataOffset > reader.size() ||
        member.compressed > reader.size() - dataOffset) {
        setError(error,
                 L"The selected ZIP member data is outside the archive.");
        return false;
    }
    std::uintmax_t available = 0;
    if (io::availableBytes(outputFile.parent_path(), available) && member.uncompressed > available) {
        setError(error,
                 L"There is not enough free space to expand the raw image.");
        return false;
    }
    // Single-card installs consume the image directly. Named extractions
    // can populate a persistent raw cache and retain their CRC check.
    Output output(requestedMember.empty() ? Output::Check::SizeOnly : Output::Check::SizeAndCrc);
    if (!output.open(outputPath, member.uncompressed, error, progress,
                     member.name))
        return false;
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
                ok = output.emit(buffer[index], error);
            position += amount;
        }
    } else {
        ok = inflate(reader, dataOffset, member.compressed, &output, error);
    }
    ok = ok && output.finish(member.uncompressed, member.crc, error);
    if (!ok) {
        output.close();
        io::removeFile(outputPath);
        return false;
    }
    result->member = member.name;
    result->bytes = output.total();
    if (error) error->clear();
    return true;
}

}  // namespace kiki::native::zip
