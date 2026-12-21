#pragma once

#include "core/SignedUpdateContract.h"
#include "modules/game_import/archive/zip/Zip.h"
#include "PlayfieldPackages.h"
#include <windows.h>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <string_view>

namespace kiki::native::playfield_bundles::python {
namespace fs = std::filesystem;

using Resource = std::string_view (*)(const wchar_t *);

inline bool verified(const fs::path &dir, const Package &package, const std::atomic<bool> &running) {
    if (GetFileAttributesW(dir.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT) return false;
    std::map<std::string, std::string> entries;
    for (const auto &entry : fs::recursive_directory_iterator(dir)) {
        if (!running || (GetFileAttributesW(entry.path().c_str()) & FILE_ATTRIBUTE_REPARSE_POINT))
            return false;
        if (entry.is_directory()) continue;
        const auto key = entry.path().lexically_relative(dir).generic_string();
        if (!entry.is_regular_file() || !update::sha256File(entry.path().wstring(), &entries[key]))
            return false;
    }
    std::string list, digest;
    for (const auto &[name, hash] : entries) list += hash + "  " + name + "\n";
    return update::sha256Bytes(list, &digest) && digest == package.treeHash;
}

// Each attempt owns a fresh staging directory. A close or failed extraction
// leaves already verified packages available for the next request.
struct Staging {
    fs::path path;
    ~Staging() { zip::removeExtractedTree(path.wstring()); }
};

inline bool install(const fs::path &root, const Package &package, const std::atomic<bool> &running,
                    Resource resource) {
    const auto target = root / package.folder;
    if (fs::exists(target)) return verified(target, package, running);
    const auto bytes = resource(package.resource);
    std::string hash;
    if (!running || bytes.size() != package.size ||
        !update::sha256Bytes(bytes, &hash) || hash != package.archiveHash) return false;
    const auto temp = root / ("stage-" + std::to_string(GetCurrentProcessId()) + "-" +
                              std::to_string(GetTickCount64()));
    if (!fs::create_directory(temp)) return false;
    const Staging staging{temp};
    const auto archive = temp / package.filename;
    std::ofstream out(archive, std::ios::binary);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    out.close();
    if (!out || !running) return false;
    const auto files = temp / "files";
    std::wstring error;
    zip::ArchiveResult result;
    if (!zip::extractArchive(archive.wstring(), files.wstring(), 160ULL * 1024 * 1024, &result, &error,
            [&](auto, auto, auto, auto) { return running.load(); }) ||
        !verified(files, package, running)) return false;
    // An independently running edition may have published the same package.
    return MoveFileExW(files.c_str(), target.c_str(), MOVEFILE_WRITE_THROUGH) ||
           verified(target, package, running);
}

inline std::string ensure(const fs::path &root, const std::atomic<bool> &running,
                          Resource resource) {
    try {
        fs::create_directories(root);
        if (GetFileAttributesW(root.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT)
            return "The drawing tools directory is redirected.";
        const auto notice = root / "SOURCES.md";
        if (!fs::exists(notice)) {
            const auto bytes = resource(L"KIKI_DRAWING_SOURCES");
            if (bytes.empty()) return "Drawing tool notices are missing.";
            std::ofstream out(notice, std::ios::binary);
            out << bytes;
            out.close();
            if (!out) return "Cannot save the drawing tool notices.";
        }
        for (const auto &package : packages) {
            if (!install(root, package, running, resource))
                return std::string("Could not unpack or verify the bundled drawing tools (") +
                       package.folder + ").";
        }
        return {};
    } catch (const std::exception &) {
        return "Cannot access the local drawing tools.";
    }
}
}  // namespace kiki::native::playfield_bundles::python
