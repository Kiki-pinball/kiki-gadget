#pragma once

#include "Palette.h"
#include "Style.h"

namespace kiki::native::ui_style::surface_style {
inline constexpr int margin = 24, mainRow = 50, nestedRow = 46, header = 37;
inline constexpr int title = 28, item = 17, value = 16, secondary = 15, label = 12;
inline constexpr int actionHeight = 44, actionCorner = 9;

// Match the portable wizard's Widgets.h roles in native dialogs. Keep
// alternate Gadget palettes and the existing tool windows independent.
namespace dialog {
inline constexpr int margin = 22, actionHeight = 38, footer = 58;
inline constexpr int title = font::headingPixels, detail = font::detailPixels;
inline constexpr tool_theme::Theme purple{
    RGB(37, 20, 47), RGB(25, 14, 33), RGB(25, 14, 33), RGB(81, 54, 94),
    RGB(208, 161, 255), RGB(58, 35, 71), RGB(85, 50, 99),
    RGB(250, 246, 255), RGB(198, 183, 209)};

inline tool_theme::Theme theme(const tool_theme::Theme &base) {
    return base.accent == tool_theme::kDefaultTheme.accent ? purple : base;
}
}

namespace tool {
inline constexpr int margin = 18, actionHeight = 36, browserInset = space::medium;
}

namespace launchpad {
inline constexpr int brand = 24, heading = 21, navigation = 16, utility = 14;
inline constexpr int compactCorner = 7, tabInset = 16;
}

namespace menu {
inline constexpr int row = 38, divider = 11, inset = 5, corner = 8;
inline constexpr int padding = 17, gutter = 28, minWidth = 184, maxWidth = 480;
}

struct Colors {
    COLORREF top, bottom, well, selected, group, line, accent, text, muted, red, green, snooze, button;
};

inline Colors colors(const tool_theme::Theme &t) {
    if (t.accent == dialog::purple.accent) {
        return {RGB(48,28,62), t.background, t.well, t.buttonPressed, RGB(64,39,78), t.edge,
                t.accent, t.text, t.muted, color::danger, RGB(161,237,116), RGB(255,212,142), t.button};
    }
    if (t.accent == tool_theme::kDefaultTheme.accent) {
        return {RGB(42,21,56), RGB(33,19,42), RGB(25,14,33), RGB(41,25,54),
                RGB(48,32,60), RGB(73,52,83), RGB(201,150,255), RGB(249,245,255),
                RGB(192,178,204), RGB(255,119,126), color::success, RGB(255,206,130), t.button};
    }
    using tool_theme::blendColor;
    return {blendColor(t.panel,t.accent,6,100), t.background, blendColor(t.well,t.button,36,100),
            blendColor(t.button,t.accent,4,100), blendColor(t.button,t.accent,12,100),
            blendColor(t.well,t.edge,72,100), blendColor(t.accent,t.text,44,100),
            t.text, t.muted, color::danger, color::success, color::warning, t.button};
}

inline COLORREF actionFill(COLORREF fill, COLORREF ink, bool active) {
    return active ? tool_theme::blendColor(fill, ink, 12, 100) : fill;
}
}
