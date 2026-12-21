#pragma once

#include "../DpiScaling.h"
#include <algorithm>

// Application presentation values live here. All distances are logical pixels
// (96 DPI), except explicitly named point sizes. Screen layout and game artwork
// are not control styles; keep those with the view that owns them.
namespace kiki::native::ui_style {

namespace space {
inline constexpr int small = 4, medium = 8, large = 12, section = 16;
}
namespace field {
inline constexpr int paddingX = space::large;
inline constexpr int paddingY = space::medium;
inline constexpr int height = 32;
inline constexpr int rowHeight = 28;
inline constexpr int corner = 10;
inline constexpr int border = 1;
}
namespace button {
inline constexpr int corner = 12;
inline constexpr int paddingX = space::large;
inline constexpr int focusInset = space::small;
}
namespace card {
inline constexpr int corner = 16, heroCorner = 24;
inline constexpr int padding = 18;
}
namespace checkBox {
inline constexpr int size = 16, gap = space::medium, corner = 4;
}
namespace scroll {
inline constexpr int width = 18, gap = space::medium, outerInset = 4;
inline constexpr int railWidth = 4, minimumThumb = 24;
inline constexpr int idleInset = 5, activeInset = 3;
}
namespace window {
inline constexpr int headerHeight = 54, iconSize = 34, iconTop = 10;
inline constexpr int margin = 14, gap = space::medium, resizeBorder = 8;
inline constexpr int corner = 16, dialogCorner = 28;
}
namespace font {
inline constexpr wchar_t bodyFace[] = L"Segoe UI";
inline constexpr wchar_t displayFace[] = L"Segoe UI Variable Display";
inline constexpr wchar_t fixedFace[] = L"Consolas";
inline constexpr int controlPoints = 9, bodyPoints = 11, detailPoints = 10;
inline constexpr int titlePoints = 15, heroPoints = 28;
inline constexpr int smallPoints = 8, compactTitlePoints = 13, choiceTitlePoints = 17, setupTitlePoints = 18;
inline constexpr int bodyPixels = 16, headingPixels = 24, captionPixels = 12;
inline constexpr int toolTitlePixels = 18, codePixels = 13, detailPixels = 14, compactBodyPixels = 15;
}

// The caller owns the HFONT. Deriving a fitted/bold font from a supplied font
// remains valid: it inherits these decisions rather than choosing a new face.
inline HFONT createPixelFont(int pixelHeight, int weight = FW_NORMAL,
                             const wchar_t *face = font::bodyFace) {
    LOGFONTW description{};
    description.lfHeight = pixelHeight;
    description.lfWeight = weight;
    description.lfCharSet = DEFAULT_CHARSET;
    description.lfQuality = CLEARTYPE_QUALITY;
    wcscpy_s(description.lfFaceName, face);
    return CreateFontIndirectW(&description);
}
inline HFONT createPointFont(UINT dpi, int points, int weight = FW_NORMAL,
                             const wchar_t *face = font::bodyFace) {
    return createPixelFont(dpi_scaling::fontHeight(dpi, points), weight, face);
}
inline HFONT createControlFont(UINT dpi) {
    return createPointFont(dpi, font::controlPoints);
}

} // namespace kiki::native::ui_style
