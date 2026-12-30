#pragma once

#include "../../../platform/ImportFile.h"
#include "../images/CardAccess.h"
#include "../images/Image.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace kiki::native::extract::detail {

std::wstring extractionIoError(const std::wstring &operation,
                               const std::filesystem::path &source,
                               const std::filesystem::path &destination,
                               std::uint32_t code);
bool moveExtractedEntry(const std::filesystem::path &source,
                        const std::filesystem::path &destination,
                        std::wstring *error);
inline void setError(std::wstring *out, const std::wstring &message) {
    if (out) *out = message;
}
inline std::wstring makeAbsolute(const std::wstring &path) {
    if (path.empty()) return path;
    // UNC paths (\\server\share) are already absolute; don't try to make them absolute again
    if (path.size() >= 2 && path[0] == L'\\' && path[1] == L'\\') {
        return std::filesystem::path(path).lexically_normal().wstring();
    }
    std::error_code failure;
    std::filesystem::path result = std::filesystem::absolute(path, failure).lexically_normal();
    return failure ? path : result.wstring();
}
bool safeTemporary(const std::filesystem::path &temporary,
                   const std::filesystem::path &parent);
void removeTemporary(const std::filesystem::path &temporary,
                     const std::filesystem::path &parent);
inline bool zipPath(const std::filesystem::path &path) {
    return io::equalCase(io::name(path.extension()), L".zip");
}
bool moveChildren(const std::filesystem::path &source,
                  const std::filesystem::path &destination,
                  std::wstring *error);
bool finalizeLinks(const std::filesystem::path &root,
                   std::wstring *error,
                   const std::function<bool(const std::filesystem::path &)> &
                       progress = {});
bool ensureStateDirectory(const std::filesystem::path &root,
                          const std::filesystem::path &relative,
                          std::wstring *error);

struct PartitionSelection {
    const image::Partition *root = nullptr;
    const image::Partition *game = nullptr;
    const image::Partition *boot = nullptr;
    ext::RandomAccessSource *rootSource = nullptr;
    ext::RandomAccessSource *gameSource = nullptr;
    std::vector<std::unique_ptr<ext::RandomAccessSource>> decryptedSources;
    std::string gameDirectory;
};

bool identifyPartitions(const std::wstring &sourceImage,
                        const image::Inventory &inventory,
                        const std::wstring &keyPath,
                        PartitionSelection *selection,
                        std::wstring *error);

}  // namespace kiki::native::extract::detail
