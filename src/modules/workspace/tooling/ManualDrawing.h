#pragma once

#include "PlayfieldBundleStore.h"
#include "core/Json.h"
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#ifdef _WIN32
#include "core/SignedUpdateContract.h"
#include "platform/windows/CentralDataRoot.h"
#else
#include <openssl/evp.h>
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
    std::ifstream input(root / "playfield-diagrams" / model / relative, std::ios::binary | std::ios::ate);
    const auto length = input.tellg();
    if (length <= 0 || length > 8 * 1024 * 1024) return false;
    std::string png(static_cast<size_t>(length), '\0');
    if (!input.seekg(0).read(png.data(), length)) return false;
    std::string digest;
#ifdef _WIN32
    if (!update::sha256Bytes(png, &digest)) return false;
#else
    unsigned char hash[32];
    if (!EVP_Digest(png.data(), png.size(), hash, nullptr, EVP_sha256(), nullptr)) return false;
    constexpr char hex[] = "0123456789abcdef";
    for (auto byte : hash) {
        digest += hex[byte >> 4];
        digest += hex[byte & 15];
    }
#endif
    if (digest != sha->string()) {
        const auto *legacy = drawing->find("legacy_sha256");
        if (!legacy || !legacy->isArray() ||
            std::none_of(legacy->array().begin(), legacy->array().end(), [&](const auto &hash) {
                return hash.isString() && digest == hash.string();
            })) return false;
    }
    *bytes = std::move(png);
    return true;
}

}  // namespace kiki::native::playfield_bundles
