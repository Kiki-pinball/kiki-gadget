#pragma once

#include "PlayfieldBundleStore.h"
#include "PlayfieldDigest.h"
#include "core/Json.h"
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#ifdef _WIN32
#include "platform/windows/CentralDataRoot.h"
#endif

namespace kiki::native::playfield_bundles {

inline std::filesystem::path drawingDataRoot() {
#ifdef _WIN32
    return centralDataRoot();
#else
    if (const char *xdg = std::getenv("XDG_DATA_HOME"); xdg && *xdg)
        return std::filesystem::path(xdg) / "Kiki/KikiData";
    if (const char *home = std::getenv("HOME"); home && *home)
        return std::filesystem::path(home) / ".local/share/Kiki/KikiData";
    return {};
#endif
}

// Only trust the model and hashes from the compiled metadata. User layouts
// live in a separate, higher-priority provider and cannot supply recipes.
inline bool readManualDrawing(const Provider &metadata, const std::string &model,
                              const std::string &relative, std::string *bytes) {
    if (relative != "artwork/playfield.png" && relative != "artwork/upper.png") return false;
    if (model.empty() || model.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789")
                             != std::string::npos) return false;
    std::string source;
    json::Value doc;
    if (!metadata.read(model, "source.json", &source) || !json::parse(source, &doc)) return false;
    const auto *drawings = doc.find("drawings");
    const auto *drawing = drawings ? drawings->find(relative.substr(8)) : nullptr;
    const auto *sha = drawing ? drawing->find("sha256") : nullptr;
    if (!sha || !sha->isString()) return false;
    static const auto root = drawingDataRoot();
    if (root.empty()) return false;
    const auto path = root / "playfield-diagrams" / model / relative;
    const auto readVerified = [&](const std::filesystem::path &candidate) {
        std::ifstream input(candidate, std::ios::binary | std::ios::ate);
        const auto length = input.tellg();
        if (length <= 0 || length > 8 * 1024 * 1024) return false;
        std::string png(static_cast<size_t>(length), '\0');
        if (!input.seekg(0).read(png.data(), length)) return false;
        std::string digest;
        if (!playfieldDigest(png, &digest)) return false;
        if (digest != sha->string()) {
            const auto *legacy = drawing->find("legacy_sha256");
            if (!legacy || !legacy->isArray() ||
                std::none_of(legacy->array().begin(), legacy->array().end(), [&](const auto &hash) {
                    return hash.isString() && digest == hash.string();
                })) return false;
        }
        *bytes = std::move(png);
        return true;
    };
    if (readVerified(path)) return true;
    const auto &digest = sha->string();
    return digest.size() == 64 && digest.find_first_not_of("0123456789abcdef") == std::string::npos &&
        readVerified(path.parent_path() / "verified" / (digest + ".png"));
}

}  // namespace kiki::native::playfield_bundles
