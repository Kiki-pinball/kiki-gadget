#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "RawImageExtraction.h"
#include "RawImageExtractionDetail.h"

#include "../filesystem/ext/Ext.h"
#include "../filesystem/fat/Fat.h"
#include "../images/Image.h"
#include "../../../platform/windows/PortableEnvironment.h"
#include "../archive/zip/Zip.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <memory>
#include <vector>

namespace fs = std::filesystem;

namespace kiki::native::extract {

using namespace detail;

bool extractAllRaw(const std::wstring &imagePath,
                   const std::wstring &destination,
                   const std::wstring &keyPath, AllResult *result,
                   std::wstring *error) {
    if (!result) return false;
    *result = {};
    const fs::path target = fs::path(makeAbsolute(destination)).lexically_normal();
    const fs::path parent = target.parent_path();
    std::error_code failure;
    if (target.empty() || fs::exists(target, failure) ||
        !fs::is_directory(parent, failure)) {
        setError(error, L"The extraction destination must be a new path under an existing directory.");
        return false;
    }
    image::Inventory inventory;
    if (!image::inspectRawImage(imagePath, &inventory, error)) return false;
    if (!card::ready(inventory.encrypted, keyPath, error)) return false;
    const fs::path stage = parent /
        (L".kiki-extract-all-" + std::to_wstring(GetCurrentProcessId()));
    if (!safeTemporary(stage, parent) || fs::exists(stage, failure) ||
        !fs::create_directory(stage, failure)) {
        setError(error, L"A private all-partition staging directory is unavailable.");
        return false;
    }
    bool fatal = false;
    bool bootNamed = false;
    for (const image::Partition &partition : inventory.partitions) {
        if (partition.type == 0x05 || partition.type == 0x0f ||
            partition.type == 0x85) continue;
        const std::uint64_t partitionOffset = partition.firstLba * 512;
        const std::uint64_t partitionBytes = partition.sectorCount * 512;
        std::wstring name;
        std::wstring localError;
        if (partition.fileSystem == image::FileSystem::Fat) {
            name = bootNamed ? L"boot-p" + std::to_wstring(partition.number)
                             : L"boot";
            bootNamed = true;
            fat::ExtractStats stats;
            if (fat::extract(imagePath, partitionOffset, partitionBytes,
                             (stage / name).wstring(), &stats, &localError)) {
                ++result->partitions;
                result->files += stats.files;
                result->directories += stats.directories;
                result->bytes += stats.bytes;
            } else {
                removeDirectoryTree((stage / name).wstring());
                ++result->skipped;
            }
            continue;
        }
        if (partition.fileSystem != image::FileSystem::Ext &&
            partition.fileSystem != image::FileSystem::Luks2) {
            ++result->skipped;
            continue;
        }
        std::unique_ptr<ext::RandomAccessSource> decrypted;
        ext::RandomAccessSource *source = nullptr;
        if (partition.fileSystem == image::FileSystem::Luks2) {
            decrypted = card::open(imagePath, partitionOffset, partitionBytes, keyPath, &localError);
            if (!decrypted) {
                setError(error, localError);
                fatal = true;
                break;
            }
            source = decrypted.get();
        }
        const bool rootfs = source
            ? ext::pathExists(*source, "/etc/init.d", true, nullptr)
            : ext::pathExists(imagePath, partitionOffset, partitionBytes,
                              "/etc/init.d", true, nullptr);
        bool game = false;
        std::vector<std::string> roots;
        const bool listed = source
            ? ext::rootEntries(*source, &roots, nullptr)
            : ext::rootEntries(imagePath, partitionOffset, partitionBytes,
                               &roots, nullptr);
        if (listed)
            for (const std::string &entry : roots) {
                const std::string gamePath = "/" + entry + "/game";
                if (source
                        ? ext::pathExists(*source, gamePath, false, nullptr)
                        : ext::pathExists(imagePath, partitionOffset,
                                          partitionBytes, gamePath, false,
                                          nullptr)) {
                    game = true;
                    break;
                }
            }
        name = rootfs ? L"rootfs" : game ? L"data" :
               L"p" + std::to_wstring(partition.number);
        if (fs::exists(stage / name, failure))
            name += L"-p" + std::to_wstring(partition.number);
        ext::ExtractStats stats;
        const bool extracted = source
            ? ext::extract(*source, (stage / name).wstring(), &stats, &localError)
            : ext::extract(imagePath, partitionOffset, partitionBytes,
                           (stage / name).wstring(), &stats, &localError);
        if (!extracted) {
            removeDirectoryTree((stage / name).wstring());
            ++result->skipped;
            continue;
        }
        if (!finalizeLinks(stage / name, &localError)) {
            setError(error, localError);
            fatal = true;
            break;
        }
        ++result->partitions;
        result->files += stats.files;
        result->directories += stats.directories;
        result->symlinks += stats.symlinks;
        result->bytes += stats.bytes;
    }
    if (fatal || !result->partitions) {
        if (!fatal)
            setError(error, L"No supported image partition could be extracted.");
        removeTemporary(stage, parent);
        return false;
    }
    if (!MoveFileExW(stage.c_str(), target.c_str(), MOVEFILE_WRITE_THROUGH)) {
        setError(error, L"Cannot publish all-partition extraction: " +
                            windowsError(GetLastError()));
        removeTemporary(stage, parent);
        return false;
    }
    if (error) error->clear();
    return true;
}

}  // namespace kiki::native::extract
