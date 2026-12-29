#pragma once

#include "platform/windows/style/Palette.h"
#include <algorithm>
#include <string>

namespace kiki::native::achievements::dashboard {

// The WebView is inset below the header. Sample the parent gradient at
// both edges of the viewport so it continues across the native margins.
inline std::string themeStyle(const tool_theme::EmbeddedPalette &palette, COLORREF shellTop,
                              int top, int bottom, int height) {
    const auto sample = [&](int y) {
        return height > 0 ? tool_theme::blendColor(shellTop, palette.background,
                                                   std::clamp(y, 0, height), height)
                          : palette.background;
    };
    std::string css = ":root{";
    const auto property = [&](const char *name, COLORREF color) {
        css += name;
        css += ":rgb(" + std::to_string(GetRValue(color)) + "," +
               std::to_string(GetGValue(color)) + "," + std::to_string(GetBValue(color)) + ");";
    };
    property("--start", sample(top));
    property("--end", sample(bottom));
    property("--paper", palette.background);
    property("--panel", palette.panel);
    property("--edge", palette.edge);
    property("--accent", palette.accent);
    property("--ink", palette.text);
    property("--muted", palette.muted);
    return css + "}";
}

} // namespace kiki::native::achievements::dashboard
