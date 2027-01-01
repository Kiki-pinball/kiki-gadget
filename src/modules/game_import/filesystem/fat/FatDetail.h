#pragma once

#include "../../../../platform/ImportFile.h"

#include "Fat.h"

#include <cstdint>
#include <string>
#include <vector>

namespace kiki::native::fat::detail {

std::uint16_t u16(const std::uint8_t *bytes);
std::uint32_t u32(const std::uint8_t *bytes);
void setError(std::wstring *out, const std::wstring &message);

class Reader {
public:
    ~Reader() = default;
    bool open(const image::CardSource &path, std::uint64_t offset,
              std::uint64_t bytes, std::wstring *error);
    bool read(std::uint64_t offset, void *output, std::size_t bytes,
              std::wstring *error) const;

private:
    image::CardReader file_;
    std::uint64_t offset_ = 0;
    std::uint64_t bytes_ = 0;
};

struct Entry {
    std::wstring name;
    std::uint32_t cluster = 0;
    std::uint32_t size = 0;
    bool directory = false;
};

class FileSystem {
public:
    bool open(const image::CardSource &path, std::uint64_t offset,
              std::uint64_t bytes, std::wstring *error);
    bool directory(std::uint32_t cluster, std::vector<Entry> *entries,
                   std::wstring *error) const;
#ifdef _WIN32
    bool stream(const Entry &entry, HANDLE output, std::wstring *error) const;
#endif

    bool stream(const Entry &entry, const ByteSink &sink,
                std::wstring *error) const;

private:
    bool next(std::uint32_t cluster, std::uint32_t *value) const;
    bool clusterBytes(std::uint32_t cluster,
                      std::vector<std::uint8_t> *bytes,
                      std::wstring *error) const;
    bool directoryBytes(std::uint32_t cluster,
                        std::vector<std::uint8_t> *bytes,
                        std::wstring *error) const;
    static bool utf16Name(const std::u16string &input, std::wstring *output);
    static bool shortName(const std::uint8_t *record, std::wstring *output);
    static bool safeName(const std::wstring &name);

    Reader reader_;
    std::uint32_t bytesPerSector_ = 0;
    std::uint32_t sectorsPerCluster_ = 0;
    std::uint32_t reservedSectors_ = 0;
    std::uint32_t fatCount_ = 0;
    std::uint32_t rootEntries_ = 0;
    std::uint32_t sectorsPerFat_ = 0;
    std::uint64_t rootDirectorySectors_ = 0;
    std::uint64_t dataStartSector_ = 0;
    std::uint64_t clusterCount_ = 0;
    unsigned bits_ = 0;
    std::uint32_t rootCluster_ = 0;
    std::vector<std::uint8_t> fat_;
};

}  // namespace kiki::native::fat::detail
