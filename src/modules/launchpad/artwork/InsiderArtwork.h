#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

namespace kiki::native::insider_artwork {
namespace fs = std::filesystem;

// Generated from the reviewed catalog. Keys are "FAMILY/reference-….png"
// or avatar names. No player, state or server-provided text enters a URL.
struct Asset {
    std::string_view key;
    std::string_view object;
    std::string_view cache;
};

enum class Kind { Badges, Avatars };
inline constexpr std::size_t maxBytes = 2 * 1024 * 1024;

inline fs::path directory(const fs::path &data, Kind kind) {
    return data / L"assets" / L"insider" /
           (kind == Kind::Badges ? L"badges" : L"avatars");
}

inline fs::path legacyBadge(const fs::path &root, const Asset &asset) {
    const auto slash = asset.key.find('/');
    return root / asset.key.substr(0, slash) / "images" / asset.key.substr(slash + 1);
}

inline bool png(std::string_view bytes, unsigned limit = 2048) {
    if (bytes.size() < 45 || bytes.size() > maxBytes ||
        bytes.substr(0, 8) != std::string_view("\x89PNG\r\n\x1a\n", 8) ||
        bytes.substr(12, 4) != "IHDR" ||
        bytes.substr(bytes.size() - 8) != std::string_view("IEND\xae\x42\x60\x82", 8))
        return false;
    for (unsigned offset : {16u, 20u}) {
        std::uint32_t edge = 0;
        for (unsigned i = 0; i < 4; ++i)
            edge = (edge << 8) | static_cast<unsigned char>(bytes[offset + i]);
        if (!edge || edge > limit) return false;
    }
    return true;
}

// This path is deliberately local-only, also used by startup and Run ROM.
inline bool readPng(const fs::path &file, std::string *bytes, unsigned limit = 2048) {
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    const auto length = input.tellg();
    if (!input || length < 45 || length > static_cast<std::streamoff>(maxBytes)) return false;
    bytes->resize(static_cast<std::size_t>(length));
    input.seekg(0);
    return input.read(bytes->data(), length) && png(*bytes, limit);
}

}  // namespace kiki::native::insider_artwork
