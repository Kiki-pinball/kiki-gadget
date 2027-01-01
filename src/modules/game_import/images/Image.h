#pragma once

#include "CardSource.h"

#include <cstdint>
#include <string>
#include <vector>

namespace kiki::native::image {

enum class FileSystem { Unknown, Fat, Ext, Luks2 };

struct Partition {
    unsigned number = 0;
    std::uint8_t type = 0;
    std::uint64_t firstLba = 0;
    std::uint64_t sectorCount = 0;
    FileSystem fileSystem = FileSystem::Unknown;
    /* Sectors the partition table promised past the end of the image file.
     * `sectorCount` is already clamped to what the file holds. */
    std::uint64_t missingSectors = 0;
};

struct Inventory {
    std::uint64_t imageBytes = 0;
    bool encrypted = false;
    std::vector<Partition> partitions;
};

bool inspectRawImage(const CardSource &path, Inventory *inventory,
                     std::wstring *error = nullptr);
const wchar_t *fileSystemName(FileSystem fileSystem);

}  // namespace kiki::native::image
