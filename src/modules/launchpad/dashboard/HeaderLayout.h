#pragma once
#include <array>

namespace kiki::launchpad::dashboard::header {
struct Rect { int x, y, width, height; };
struct Layout {
    std::array<Rect, 2> tabs;
    Rect updates, palette, scaling, orientation;
    int contentOffset;
};
inline Layout layout(int width) {
    const bool wrapped = width < 1200;
    const bool narrow = width < 900;
    // On portrait displays the display shortcuts share the navigation row.
    const int scalingX = narrow ? width - 122 : width - 274;
    constexpr int paletteWidth = 148;
    const int paletteX = (narrow ? width - 178 : scalingX) - 10 - paletteWidth;
    const int updatesWidth = width < 760 ? 110 : 184;
    Layout result{{}, {paletteX - 10 - updatesWidth, 16, updatesWidth, 38},
        {paletteX, 16, paletteWidth, 38}, {scalingX, narrow ? 64 : 16, 38, 38},
        {scalingX + 44, narrow ? 64 : 16, 38, 38}, wrapped ? 48 : 0};
    int x = wrapped ? 20 : 152;
    constexpr int widths[] = {84, 198};
    for (std::size_t i = 0; i < result.tabs.size(); ++i) {
        result.tabs[i] = {x, wrapped ? 58 : 10, widths[i], 50};
        x += widths[i] + 4;
    }
    return result;
}
} // namespace kiki::launchpad::dashboard::header
