#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "ImageTools.h"
#include "ImageToolsDetail.h"

#include "../filesystem/fat/Fat.h"
#include "../../../platform/windows/PortableEnvironment.h"

#include <filesystem>

namespace fs = std::filesystem;

namespace kiki::native::imagetools {

bool cat(const std::wstring &imagePath, unsigned number,
         const std::string &guestPath, void *outputHandle,
         std::uint64_t *written, std::wstring *error) {
    using namespace detail;
    image::Inventory inventory;
    if (!inspect(imagePath, &inventory, error)) return false;
    const image::Partition *selected = partition(inventory, number);
    if (!selected) {
        setError(error, L"No such partition: " + std::to_wstring(number));
        return false;
    }
    if (selected->fileSystem == image::FileSystem::Fat) {
        std::string normalized = guestPath;
        while (!normalized.empty() && normalized.front() == '/')
            normalized.erase(normalized.begin());
        if (normalized.find('/') != std::string::npos || normalized.empty()) {
            setError(error, L"FAT cat accepts one root filename.");
            return false;
        }
        return fat::streamRootFile(imagePath, offset(*selected), bytes(*selected),
                                   wide(normalized), outputHandle, written, error);
    }
    if (selected->fileSystem != image::FileSystem::Ext) {
        setError(error,
                 L"The selected partition is not a plaintext ext or FAT filesystem.");
        return false;
    }
    return ext::streamFile(imagePath, offset(*selected), bytes(*selected),
                           guestPath, outputHandle, written, error);
}

bool dump(const std::wstring &imagePath, unsigned number,
          const std::string &guestPath, const std::wstring &destination,
          std::uint64_t *fileCount, std::uint64_t *byteCount,
          std::wstring *error) {
    using namespace detail;
    if (!fileCount || !byteCount || destination.empty() ||
        GetFileAttributesW(destination.c_str()) != INVALID_FILE_ATTRIBUTES) {
        setError(error, L"The dump destination must not already exist.");
        return false;
    }
    image::Inventory inventory;
    if (!inspect(imagePath, &inventory, error)) return false;
    const image::Partition *selected = partition(inventory, number);
    if (!selected) {
        setError(error, L"No such partition: " + std::to_wstring(number));
        return false;
    }
    const fs::path target = fs::path(detail::makeAbsolute(destination)).lexically_normal();
    const fs::path parent = target.parent_path();
    std::error_code failure;
    if (!fs::is_directory(parent, failure)) {
        setError(error, L"The dump destination parent is not a directory.");
        return false;
    }
    const fs::path stage = parent /
        (L".kiki-dump-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
         std::to_wstring(GetTickCount64()));
    if (!safeStage(stage, parent) || fs::exists(stage, failure)) {
        setError(error, L"A safe temporary dump path could not be allocated.");
        return false;
    }
    bool extracted = false;
    if (selected->fileSystem == image::FileSystem::Fat) {
        if (guestPath != "/" && !guestPath.empty())
            setError(error, L"FAT dump accepts only the whole partition root.");
        else {
            fat::ExtractStats stats;
            extracted = fat::extract(imagePath, offset(*selected),
                                     bytes(*selected), stage.wstring(), &stats,
                                     error);
            *fileCount = stats.files;
            *byteCount = stats.bytes;
        }
    } else if (selected->fileSystem == image::FileSystem::Ext) {
        ext::ExtractStats stats;
        extracted = ext::extractPath(imagePath, offset(*selected),
                                     bytes(*selected), guestPath,
                                     stage.wstring(), &stats, error);
        *fileCount = stats.files;
        *byteCount = stats.bytes;
    } else {
        setError(error,
                 L"The selected partition is not a plaintext ext or FAT filesystem.");
    }
    if (extracted && MoveFileExW(stage.c_str(), target.c_str(),
                                 MOVEFILE_WRITE_THROUGH))
        return true;
    if (extracted)
        setError(error, L"Cannot publish the completed dump: " +
                            windowsError(GetLastError()));
    if (safeStage(stage, parent)) removeDirectoryTree(stage.wstring());
    return false;
}

}  // namespace kiki::native::imagetools
