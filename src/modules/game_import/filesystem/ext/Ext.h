#pragma once

#include <cstdint>
#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace kiki::native::ext {

class RandomAccessSource {
public:
    virtual ~RandomAccessSource() = default;
    virtual std::uint64_t size() const = 0;
    virtual bool read(std::uint64_t offset, void *output, size_t bytes,
                      std::wstring *error = nullptr) const = 0;
};

struct Info {
    std::uint32_t blockSize = 0;
    std::uint32_t inodeSize = 0;
    std::uint64_t totalBytes = 0;
    std::string label;
    std::string uuid;
};

struct ExtractStats {
    std::uint64_t files = 0;
    std::uint64_t directories = 0;
    std::uint64_t symlinks = 0;
    std::uint64_t bytes = 0;
};

using ExtractProgress = std::function<bool(
    std::wstring_view currentPath, const ExtractStats &stats)>;

struct ListEntry {
    std::string name;
    std::string path;
    char kind = '?';
    std::uint16_t mode = 0;
    std::uint64_t size = 0;
    std::string linkTarget;
    std::uint32_t inode = 0;
    // i_mtime, in seconds since the Unix epoch.
    std::uint32_t modified = 0;
};

// Receives a file's bytes in order; returning false stops the read.
using ByteSink = std::function<bool(const std::uint8_t *data, std::size_t bytes)>;

namespace detail {
class FileSystem;
}

// One opened ext filesystem for many reads: list a tree once, then read each
// listed file by inode without resolving its path again.
class Volume {
public:
    Volume();
    ~Volume();
    Volume(const Volume &) = delete;
    Volume &operator=(const Volume &) = delete;
    bool open(const std::wstring &imagePath, std::uint64_t partitionOffset,
              std::uint64_t partitionBytes, std::wstring *error = nullptr);
    bool open(RandomAccessSource &source, std::wstring *error = nullptr);
    // Parents come before their children; "." and ".." are omitted.
    bool list(std::string_view guestPath, bool recursive,
              std::vector<ListEntry> *entries,
              std::wstring *error = nullptr) const;
    bool readHead(const ListEntry &file, std::size_t maximumBytes,
                  std::vector<std::uint8_t> *bytes,
                  std::wstring *error = nullptr) const;
    bool readAll(const ListEntry &file, std::vector<std::uint8_t> *bytes,
                 std::wstring *error = nullptr) const;
    // Streams a regular file, holes as zeros, exactly file.size bytes.
    bool stream(const ListEntry &file, const ByteSink &sink,
                std::wstring *error = nullptr) const;

private:
    std::unique_ptr<detail::FileSystem> fileSystem_;
};

bool inspect(const std::wstring &imagePath, std::uint64_t partitionOffset,
             std::uint64_t partitionBytes, Info *info,
             std::wstring *error = nullptr);
bool inspect(RandomAccessSource &source, Info *info,
             std::wstring *error = nullptr);
bool pathExists(const std::wstring &imagePath, std::uint64_t partitionOffset,
                std::uint64_t partitionBytes, std::string_view guestPath,
                bool directory, std::wstring *error = nullptr);
bool pathExists(RandomAccessSource &source, std::string_view guestPath,
                bool directory, std::wstring *error = nullptr);
bool rootEntries(const std::wstring &imagePath, std::uint64_t partitionOffset,
                 std::uint64_t partitionBytes,
                 std::vector<std::string> *names,
                 std::wstring *error = nullptr);
bool rootEntries(RandomAccessSource &source, std::vector<std::string> *names,
                 std::wstring *error = nullptr);
bool list(const std::wstring &imagePath, std::uint64_t partitionOffset,
          std::uint64_t partitionBytes, std::string_view guestPath,
          bool recursive, std::vector<ListEntry> *entries,
          std::wstring *error = nullptr);
bool list(RandomAccessSource &source, std::string_view guestPath,
          bool recursive, std::vector<ListEntry> *entries,
          std::wstring *error = nullptr);
bool readFile(const std::wstring &imagePath, std::uint64_t partitionOffset,
              std::uint64_t partitionBytes, std::string_view guestPath,
              std::vector<std::uint8_t> *bytes,
              std::wstring *error = nullptr);
bool readFile(RandomAccessSource &source, std::string_view guestPath,
              std::vector<std::uint8_t> *bytes,
              std::wstring *error = nullptr);
bool readFileHead(const std::wstring &imagePath,
                  std::uint64_t partitionOffset,
                  std::uint64_t partitionBytes,
                  std::string_view guestPath, size_t maximumBytes,
                  std::vector<std::uint8_t> *bytes,
                  std::wstring *error = nullptr);
bool streamFile(const std::wstring &imagePath, std::uint64_t partitionOffset,
                std::uint64_t partitionBytes, std::string_view guestPath,
                void *outputHandle, std::uint64_t *bytes,
                std::wstring *error = nullptr);
bool streamFile(RandomAccessSource &source, std::string_view guestPath,
                void *outputHandle, std::uint64_t *bytes,
                std::wstring *error = nullptr);
bool extractPath(const std::wstring &imagePath,
                 std::uint64_t partitionOffset,
                 std::uint64_t partitionBytes,
                 std::string_view guestPath,
                 const std::wstring &destination,
                 ExtractStats *stats, std::wstring *error = nullptr);
bool extractPath(RandomAccessSource &source, std::string_view guestPath,
                 const std::wstring &destination,
                 ExtractStats *stats, std::wstring *error = nullptr);
bool extract(const std::wstring &imagePath, std::uint64_t partitionOffset,
             std::uint64_t partitionBytes, const std::wstring &destination,
             ExtractStats *stats, std::wstring *error = nullptr,
             const ExtractProgress &progress = {});
bool extract(RandomAccessSource &source, const std::wstring &destination,
             ExtractStats *stats, std::wstring *error = nullptr,
             const ExtractProgress &progress = {});

// User-facing message for a failure to flag an extraction destination
// case-sensitive, keyed by the Windows error code the flag attempt
// produced. Shared by every module that enables FileCaseSensitiveInfo.
std::wstring caseSensitiveDestinationGuidance(unsigned long windowsErrorCode,
                                              const std::wstring &destination);

// Pre-flight check, callable before any large import work begins, that a
// destination created under parentDirectory can be flagged case-sensitive.
// The caller must ensure parentDirectory exists. Creates a uniquely named
// probe subdirectory, flags it through the same mechanism the real
// extractions use, and always removes it again; no probe directory is left
// behind on any path. Returns true when the flag can be enabled, or false
// with *guidance set to the user-facing explanation.
bool probeCaseSensitiveDestinationSupport(const std::wstring &parentDirectory,
                                          std::wstring *guidance);

}  // namespace kiki::native::ext
