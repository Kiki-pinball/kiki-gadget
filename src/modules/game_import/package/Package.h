#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace kiki::native::package {

struct FileDigests {
    std::uint64_t size = 0;
    std::string sha256;
    std::string md5;
};

struct ElfIdentity {
    std::string platform;
    std::string guestAbi;
    std::string interpreter;
};

struct SidxHeader {
    std::string name;
    std::string version;
    std::string packageType;
    std::uint32_t count = 0;
    std::uint64_t totalSize = 0;
    bool hasTotalSize = false;
    std::uint64_t sdatOffset = 0;
};

struct SidxRecord {
    std::string path;
    std::uint64_t size = 0;
    std::uint64_t offset = 0;
    std::uint16_t permissions = 0;
    std::uint16_t uid = 0;
    std::string md5;
};

bool readBoundedFile(const std::wstring &path, std::uint64_t maximum,
                     std::vector<std::uint8_t> *bytes,
                     std::wstring *error = nullptr);
bool hashFile(const std::wstring &path, FileDigests *digests,
              std::wstring *error = nullptr);
bool hashBytes(const std::vector<std::uint8_t> &bytes, FileDigests *digests,
               std::wstring *error = nullptr);
bool hashFileRange(const std::wstring &path, std::uint64_t offset,
                   std::uint64_t size, FileDigests *digests,
                   std::wstring *error = nullptr);
// Reads the ELF header and PT_INTERP of a game executable. digests may be
// null to skip hashing the whole file, which is the only expensive part.
bool inspectElfFile(const std::wstring &path, ElfIdentity *identity,
                    FileDigests *digests, std::wstring *error = nullptr);
// Only prepared files may target an optional runtime without a card reader.
enum class ElfSource { Card, Prepared };
// The same identity for an executable read from somewhere other than a local
// file, such as a card image: head is its first bytes and must cover the ELF
// and program headers and PT_INTERP.
bool inspectElfHead(const std::vector<std::uint8_t> &head,
                    std::uint64_t fileSize, ElfIdentity *identity,
                    std::wstring *error = nullptr, ElfSource source = ElfSource::Card);
bool elfLoaderMatches(const std::wstring &path, std::string_view guestAbi);
bool parseSidx(const std::vector<std::uint8_t> &bytes, SidxHeader *header,
               std::vector<SidxRecord> *records,
               std::wstring *error = nullptr);

}  // namespace kiki::native::package
