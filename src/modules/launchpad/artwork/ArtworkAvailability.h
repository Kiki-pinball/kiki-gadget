#pragma once

#include "ArtworkPacks.h"
#include "platform/windows/CentralDataRoot.h"
#include <filesystem>
#include <fstream>
#include <map>
#include "core/SignedUpdateContract.h"

namespace kiki::native::artwork {
inline std::filesystem::path root(const std::filesystem::path &data, const Pack &pack) {
    return data / L"assets" / pack.id;
}

// The release pins one digest of sorted UTF-8 paths and sizes. Existing
// installations already have a revision marker and need no new sidecar.
using Inventory = std::map<std::string, std::uint64_t>;
inline bool matchesInventory(const Pack &pack, const Inventory &files) {
    if (!pack.inventory || files.size() != pack.count) return false;
    std::string manifest, digest;
    for (const auto &[path, size] : files)
        manifest += path + "\t" + std::to_string(size) + "\n";
    return update::sha256Bytes(manifest, &digest) && digest == pack.inventory;
}

inline bool hasCurrentRevision(const std::filesystem::path &data, const Pack &pack) {
    if (data.empty()) return false;
    const auto directory = root(data, pack);
    std::ifstream marker(directory / L".complete", std::ios::binary);
    std::string revision;
    std::getline(marker, revision);
    return revision == pack.revision;
}

inline bool installed(const std::filesystem::path &data, const Pack &pack) {
    if (!hasCurrentRevision(data, pack)) return false;
    const auto directory = root(data, pack);
    if (pack.inventory) {
        namespace fs = std::filesystem;
        Inventory files;
        std::error_code ec;
        for (fs::recursive_directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec)) {
            if (it->is_symlink(ec) || ec) return false;
            if (it->is_directory(ec)) continue;
            const auto &path = it->path();
            if (ec || !it->is_regular_file(ec) || ec) return false;
            if (path.extension() != L".png" && path.extension() != L".jpg") continue;
            const auto name = path.lexically_relative(directory).generic_u8string();
            files.emplace(std::string(name.begin(), name.end()), it->file_size(ec));
            if (ec || files.size() > pack.count) return false;
        }
        return !ec && matchesInventory(pack, files);
    }
    for (unsigned i = 0; i < pack.count; ++i) {
        std::error_code ec;
        const auto path = directory / pack.files[i].path;
        if (!std::filesystem::is_regular_file(path, ec) || ec ||
            std::filesystem::file_size(path, ec) != pack.files[i].bytes || ec) return false;
    }
    return true;
}
inline bool achievementsInstalled() { return installed(centralDataRoot(), achievements); }
}
