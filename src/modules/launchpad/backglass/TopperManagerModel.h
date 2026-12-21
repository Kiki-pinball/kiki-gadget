#pragma once

#include <string>
#include <vector>

/* The rows of the per-game topper manager: everything topper-shaped that
 * belongs to ONE table — the downloaded video beside it, the installed
 * Kiki topper image, and the game's built-in live-LED Kiki topper when it
 * has one. Kiki rows are flagged so the view can make them stand out, and
 * the row that the next launch shows is marked. Pure: the caller supplies
 * what is installed; nothing here touches a window or the disk. */
namespace kiki::native::backglass {

struct TopperFileRow {
    enum class Kind { KikiBuiltIn, KikiImage, StaticImage, Video };
    Kind kind = Kind::Video;
    std::wstring path;    // empty for the built-in Kiki topper
    std::wstring title;   // file name, or "<game>'s Kiki topper"
    std::wstring detail;  // "Downloaded topper video · 12.3 MB"
    bool kiki = false;    // drawn to stand out
    bool active = false;  // what the next launch shows
    bool deletable = false;
};

/* Builds the manager's rows, Kiki's own toppers first. `activeKind` is the
 * app's answer to what the next launch shows: L"video", L"image", L"kiki", or empty
 * when the topper is off or nothing is available. An active "kiki" marks
 * the built-in row when the game has one (the plugin prefers the live-LED
 * layout over an image), otherwise the image row. */
std::vector<TopperFileRow> topperFileRows(
    const std::wstring &videoPath, unsigned long long videoSizeBytes,
    const std::wstring &imagePath, unsigned long long imageSizeBytes,
    bool kikiBuiltIn, const std::wstring &gameLabel,
    const std::wstring &activeKind, bool staticImage = false);

/* "512 KB", "12.3 MB", "1.2 GB" for row details. */
std::wstring topperSizeLabel(unsigned long long bytes);

}  // namespace kiki::native::backglass
