#pragma once

#include "Image.h"
#include "../filesystem/ext/Ext.h"
#include "../package/Package.h"

#include <filesystem>
#include <string>
#include <vector>

namespace kiki::native::imagetools::detail {

struct LoadedIndex {
    image::Partition gamePartition;
    std::string name;
    package::SidxHeader header;
    std::vector<package::SidxRecord> records;
};

// One ext game partition, reachable either directly inside a raw image or
// through an already-opened source (an additional partition reader).
struct ExtPartitionAccess {
    const std::wstring *imagePath = nullptr;
    std::uint64_t offset = 0;
    std::uint64_t bytes = 0;
    ext::RandomAccessSource *source = nullptr;
};

void setError(std::wstring *out, const std::wstring &message);
std::wstring makeAbsolute(const std::wstring &path);
const image::Partition *partition(const image::Inventory &inventory,
                                  unsigned number);
std::uint64_t offset(const image::Partition &value);
std::uint64_t bytes(const image::Partition &value);
bool inspect(const std::wstring &path, image::Inventory *inventory,
             std::wstring *error);
bool endsWith(std::string value, const char *suffix);
bool findGamePartition(const std::wstring &path,
                       const image::Inventory &inventory,
                       const image::Partition **selected,
                       std::wstring *error);
bool loadIndex(const std::wstring &path, LoadedIndex *result,
               std::wstring *error);
bool loadIndexFrom(const ExtPartitionAccess &access, LoadedIndex *result,
                   std::wstring *error, bool headerOnly = false);
std::wstring renderIndex(
    const std::string &name, const package::SidxHeader &header,
    const std::vector<package::SidxRecord> &records);
bool safeStage(const std::filesystem::path &stage,
               const std::filesystem::path &parent);

}  // namespace kiki::native::imagetools::detail
