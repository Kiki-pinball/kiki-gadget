#pragma once

#include "../../../../platform/ImportFile.h"

#include "Ext.h"

#include <cstdint>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace kiki::native::ext::detail {

std::uint16_t u16(const std::uint8_t *bytes);
std::uint32_t u32(const std::uint8_t *bytes);
void setError(std::wstring *out, const std::wstring &message);

class FileSource final : public RandomAccessSource {
public:
    ~FileSource() override = default;
    bool open(const std::wstring &path, std::uint64_t offset,
              std::uint64_t bytes, std::wstring *error);
    std::uint64_t size() const override;
    bool read(std::uint64_t relative, void *output, std::size_t bytes,
              std::wstring *error) const override;

private:
    io::File file_;
    std::uint64_t offset_ = 0;
    std::uint64_t bytes_ = 0;
};

struct Extent {
    std::uint32_t logical = 0;
    std::uint64_t physical = 0;
    std::uint32_t count = 0;
    bool initialized = true;
};

struct DirEntry {
    std::string name;
    std::uint32_t inode = 0;
    std::uint8_t type = 0;
};

class FileSystem {
public:
    bool open(const std::wstring &path, std::uint64_t offset,
              std::uint64_t bytes, std::wstring *error);
    bool open(RandomAccessSource &source, std::wstring *error);
    Info info() const;
    bool inode(std::uint32_t number, std::vector<std::uint8_t> *node,
               std::wstring *error) const;
    bool stat(std::uint32_t number, std::uint16_t *mode, std::uint64_t *size,
              std::wstring *error, std::uint32_t *modified = nullptr) const;
    bool readFile(std::uint32_t number, std::vector<std::uint8_t> *output,
                  std::wstring *error) const;
    bool readFileHead(std::uint32_t number, std::size_t maximum,
                      std::vector<std::uint8_t> *output,
                      std::wstring *error) const;
#ifdef _WIN32
    bool streamFile(std::uint32_t number, HANDLE output,
                    std::uint64_t *fileBytes, std::wstring *error) const;
#endif

    bool streamFile(std::uint32_t number, const ByteSink &sink,
                    std::uint64_t *fileBytes, std::wstring *error) const;
    bool directory(std::uint32_t number, std::vector<DirEntry> *entries,
                   std::wstring *error) const;
    bool readLink(std::uint32_t number, std::vector<std::uint8_t> *output,
                  std::wstring *error) const;
    bool resolve(std::string_view guestPath, std::uint32_t *number,
                 std::wstring *error) const;

private:
    bool loadGeometry(std::uint64_t bytes, std::wstring *error);
    bool extentNode(const std::vector<std::uint8_t> &node,
                    std::vector<Extent> *output, unsigned budget,
                    std::wstring *error) const;
    bool indirect(std::uint32_t block, unsigned level,
                  std::vector<std::uint32_t> *blocks, std::size_t maximum,
                  std::wstring *error) const;
    bool blockList(const std::vector<std::uint8_t> &node,
                   std::vector<Extent> *output, std::wstring *error) const;

    std::unique_ptr<FileSource> ownedReader_;
    RandomAccessSource *reader_ = nullptr;
    std::uint32_t blockSize_ = 0;
    std::uint32_t inodesPerGroup_ = 0;
    std::uint32_t inodeSize_ = 0;
    std::uint32_t firstBlock_ = 0;
    std::uint32_t descriptorSize_ = 0;
    std::uint64_t totalBytes_ = 0;
    std::string label_;
    std::string uuid_;
};

bool listOpened(FileSystem *fileSystem, std::string_view guestPath,
                bool recursive, std::vector<ListEntry> *entries,
                std::wstring *error);
bool readOpened(FileSystem *fileSystem, std::string_view guestPath,
                std::vector<std::uint8_t> *bytes, std::wstring *error);
bool readHeadOpened(FileSystem *fileSystem, std::string_view guestPath,
                    std::size_t maximum,
                    std::vector<std::uint8_t> *bytes, std::wstring *error);
#ifdef _WIN32
bool streamOpened(FileSystem *fileSystem, std::string_view guestPath,
                  HANDLE output, std::uint64_t *bytes, std::wstring *error);
#endif

bool extractOpened(FileSystem *fileSystem, std::string_view guestPath,
                   const std::wstring &destination, ExtractStats *stats,
                   std::wstring *error);
bool createCaseSensitiveExtractionDestination(const std::wstring &path,
                                              std::wstring *error);
bool extractDirectory(const FileSystem &fileSystem, std::uint32_t inode,
                      const std::wstring &destination, ExtractStats *stats,
                      std::set<std::uint32_t> *ancestors, unsigned depth,
                      std::wstring *error,
                      const ExtractProgress &progress);

}  // namespace kiki::native::ext::detail
