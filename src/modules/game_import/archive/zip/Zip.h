#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace kiki::native::zip {

struct ExtractResult {
    std::string member;
    std::uint64_t bytes = 0;
};

// Only compressed cards need a seek index.
inline constexpr std::uint64_t maxIndexedCardBytes = 64ULL << 30;

inline constexpr bool canStreamCard(std::uint64_t size, bool stored) {
    return stored || size <= maxIndexedCardBytes;
}

struct ImageMember {
    std::string name;
    std::uint64_t size = 0;
    std::uint32_t crc32 = 0;
    bool stored = false;
};

struct ArchiveMember {
    std::string name;
    std::uint64_t compressedBytes = 0;
    std::uint64_t uncompressedBytes = 0;
    bool directory = false;
    bool symbolicLink = false;
};

struct ArchiveResult {
    std::uint64_t files = 0;
    std::uint64_t directories = 0;
    std::uint64_t bytes = 0;
};

using ArchiveProgress = std::function<bool(
    std::uint64_t completedBytes, std::uint64_t totalBytes,
    std::uint64_t completedFiles, std::uint64_t totalFiles)>;
// Called before decoding each file, including large single-file archives.
using MemberStarted = std::function<void(const std::wstring &filename,
    std::uint64_t completedBytes, std::uint64_t totalBytes,
    std::uint64_t completedFiles, std::uint64_t totalFiles)>;
using ImageProgress = std::function<bool(
    std::uint64_t completedBytes, std::uint64_t totalBytes,
    const std::string &member)>;

bool inspectArchive(const std::wstring &archivePath,
                    std::vector<ArchiveMember> *members,
                    std::wstring *error = nullptr);
bool extractArchive(const std::wstring &archivePath,
                    const std::wstring &destination,
                    std::uint64_t maximumExpandedBytes,
                    ArchiveResult *result,
                    std::wstring *error = nullptr,
                    const ArchiveProgress &progress = {});
bool extractWithMemberProgress(const std::wstring &archivePath,
    const std::wstring &destination, std::uint64_t maximumExpandedBytes,
    ArchiveResult *result, std::wstring *error, const ArchiveProgress &progress,
    const MemberStarted &started);
// Extracts into a new Windows case-sensitive directory and preserves archive
// names exactly. This is reserved for Linux-root packages whose case-only
// filename pairs are meaningful; ordinary Windows package extraction should
// continue to use extractArchive and its case-insensitive duplicate checks.
bool extractCaseSensitiveArchive(
    const std::wstring &archivePath, const std::wstring &destination,
    std::uint64_t maximumExpandedBytes, ArchiveResult *result,
    std::wstring *error = nullptr,
    const ArchiveProgress &progress = {});
bool removeExtractedTree(const std::wstring &path);

// Reads only the bounded ZIP central directory and returns import-eligible
// .raw/.iso members in archive order. No member payload is expanded.
bool inspectImageMembers(const std::wstring &archivePath,
                         std::vector<ImageMember> *members,
                         std::wstring *error = nullptr);

// Extracts the sole .raw/.img/.iso member to a new output file. ZIP paths are
// never materialized, so archive names cannot escape the selected directory.
bool extractSingleImage(const std::wstring &archivePath,
                        const std::wstring &outputPath,
                        ExtractResult *result,
                        std::wstring *error = nullptr,
                        const ImageProgress &progress = {});
bool extractImageMember(const std::wstring &archivePath,
                        const std::string &requestedMember,
                        const std::wstring &outputPath,
                        ExtractResult *result,
                        std::wstring *error = nullptr,
                        const ImageProgress &progress = {});

// Extracts one member named exactly as listed by inspectArchive to a new
// output file chosen by the caller. The archive path is never materialized,
// so this is the safe way to lift a single asset out of a user download.
bool extractNamedMember(const std::wstring &archivePath,
                        const std::string &memberName,
                        const std::wstring &outputPath,
                        std::wstring *error = nullptr);

// Reads a single-member archive entirely in memory, without temporary files.
// The exact member name, expansion bound, size, and CRC must all match before
// output is replaced. Intended for small packaged resources, not disk images.
bool readSingleMember(std::string_view archive, const std::string &memberName,
                      std::uint64_t maximumExpandedBytes, std::string *output,
                      std::wstring *error = nullptr);

}  // namespace kiki::native::zip
