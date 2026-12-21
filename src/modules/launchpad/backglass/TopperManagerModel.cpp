#include "TopperManagerModel.h"

#include <cstdio>
#include <filesystem>
#include <iterator>

namespace kiki::native::backglass {
namespace {

std::wstring fileTitle(const std::wstring &path) {
    return std::filesystem::path(path).filename().wstring();
}

}  // namespace

std::vector<TopperFileRow> topperFileRows(
    const std::wstring &videoPath, unsigned long long videoSizeBytes,
    const std::wstring &imagePath, unsigned long long imageSizeBytes,
    bool kikiBuiltIn, const std::wstring &gameLabel,
    const std::wstring &activeKind, bool staticImage) {
    std::vector<TopperFileRow> rows;
    const bool kikiActive = activeKind == L"kiki";
    if (kikiBuiltIn) {
        TopperFileRow row;
        row.kind = TopperFileRow::Kind::KikiBuiltIn;
        row.title = (gameLabel.empty() ? L"This game" : gameLabel) +
                    L"'s Kiki topper";
        row.detail = L"Kiki topper · game-driven artwork and lighting · "
                     L"built into Kiki";
        row.kiki = true;
        row.active = kikiActive;
        rows.push_back(std::move(row));
    }
    if (!imagePath.empty()) {
        TopperFileRow row;
        row.kind = staticImage ? TopperFileRow::Kind::StaticImage : TopperFileRow::Kind::KikiImage;
        row.path = imagePath;
        row.title = fileTitle(imagePath);
        row.detail = std::wstring(staticImage ? L"Downloaded topper image · " : L"Kiki topper · image · ") +
                     topperSizeLabel(imageSizeBytes);
        row.kiki = !staticImage;
        /* The plugin prefers the live-LED layout, so an active Kiki
         * topper is the built-in one whenever the game has it. */
        row.active = staticImage ? activeKind == L"image" : kikiActive && !kikiBuiltIn;
        row.deletable = true;
        rows.push_back(std::move(row));
    }
    if (!videoPath.empty()) {
        TopperFileRow row;
        row.kind = TopperFileRow::Kind::Video;
        row.path = videoPath;
        row.title = fileTitle(videoPath);
        row.detail = L"Downloaded topper video · " +
                     topperSizeLabel(videoSizeBytes);
        row.active = activeKind == L"video";
        row.deletable = true;
        rows.push_back(std::move(row));
    }
    return rows;
}

std::wstring topperSizeLabel(unsigned long long bytes) {
    wchar_t text[32]{};
    if (bytes < 1024ull * 1024ull) {
        std::swprintf(text, std::size(text), L"%llu KB",
                      (bytes + 1023ull) / 1024ull);
    } else if (bytes < 1024ull * 1024ull * 1024ull) {
        std::swprintf(text, std::size(text), L"%.1f MB",
                      static_cast<double>(bytes) / (1024.0 * 1024.0));
    } else {
        std::swprintf(text, std::size(text), L"%.1f GB",
                      static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0));
    }
    return text;
}

}  // namespace kiki::native::backglass
