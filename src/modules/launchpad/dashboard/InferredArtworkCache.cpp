#include "InferredArtworkCache.h"

#include <windows.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

namespace kiki::launchpad::dashboard::inferred_artwork_cache {
namespace {

namespace fs = std::filesystem;

std::wstring widen(const std::string &utf8) {
    if (utf8.empty()) return {};
    const int length = MultiByteToWideChar(CP_UTF8, 0, utf8.data(),
                                          static_cast<int>(utf8.size()),
                                          nullptr, 0);
    std::wstring wide(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()),
                        wide.data(), length);
    return wide;
}

std::string narrow(const std::wstring &wide) {
    if (wide.empty()) return {};
    const int length = WideCharToMultiByte(CP_UTF8, 0, wide.data(),
                                          static_cast<int>(wide.size()),
                                          nullptr, 0, nullptr, nullptr);
    std::string utf8(static_cast<std::size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()),
                        utf8.data(), length, nullptr, nullptr);
    return utf8;
}

}  // namespace

void load(const std::wstring &path, Cache *cache) {
    if (!cache || path.empty()) return;
    std::ifstream in(fs::path(path), std::ios::binary);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::size_t tab = line.find('\t');
        if (tab == std::string::npos) continue;
        const std::wstring root = widen(line.substr(0, tab));
        const std::wstring artwork = widen(line.substr(tab + 1));
        if (root.empty()) continue;
        std::error_code ignored;
        if (!artwork.empty() && !fs::is_regular_file(fs::path(artwork), ignored))
            continue;
        (*cache)[root] = artwork;
    }
}

void save(const std::wstring &path, const Cache &cache) {
    if (path.empty()) return;
    std::error_code ignored;
    fs::create_directories(fs::path(path).parent_path(), ignored);
    std::ofstream out(fs::path(path), std::ios::binary | std::ios::trunc);
    for (const auto &[root, artwork] : cache)
        out << narrow(root) << '\t' << narrow(artwork) << '\n';
}

}  // namespace kiki::launchpad::dashboard::inferred_artwork_cache
