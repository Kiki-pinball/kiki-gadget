#pragma once
#include <array>

namespace kiki::native::launchpad_dock {
struct Button { int x = 0, y = 0, width = 0; bool visible = true; };
struct Layout { std::array<Button, 7> buttons; };
inline int requiredWidth(bool kiki, bool secondScreen) {
    return 174 + 124 + 156 + 104 + 3 * 12 + 96 +
        (kiki ? 120 + 128 + 2 * 12 : 0) + (secondScreen ? 128 + 12 : 0);
}
inline int height(int width, bool kiki, bool secondScreen) {
    if (width >= 780) return width < requiredWidth(kiki, secondScreen) ? 112 : 62;
    const int sizes[] = {174,124,156,104,secondScreen ? 128 : 0,kiki ? 128 : 0,kiki ? 120 : 0};
    int rows = 1, used = 0;
    for (int size : sizes) {
        if (!size) continue;
        if (used && used + 12 + size > width - 96) { ++rows; used = 0; }
        used += (used ? 12 : 0) + size;
    }
    return rows * 50 + 12;
}
inline Layout layout(int width, int windowHeight, bool kiki, bool secondScreen) {
    Layout result{{Button{0, 0, 174}, Button{0, 0, 124}, Button{0, 0, 156},
        Button{0, 0, 104}, Button{0, 0, 128, secondScreen},
        Button{0, 0, 128, kiki}, Button{0, 0, 120, kiki}}};
    const int dockHeight = height(width, kiki, secondScreen);
    const int y = windowHeight - 6 - dockHeight - 18 + 11;
    if (width < 780) {
        int x = 48, rowY = y;
        for (auto &button : result.buttons) {
            if (!button.visible) continue;
            if (x > 48 && x + button.width > width - 48) { x = 48; rowY += 50; }
            button.x = x; button.y = rowY;
            x += button.width + 12;
        }
        return result;
    }
    int x = 48;
    for (std::size_t i = 0; i < 3; ++i) {
        result.buttons[i].x = x; result.buttons[i].y = y;
        x += result.buttons[i].width + 12;
    }
    x = width - 48;
    for (int i = 6; i >= 3; --i) {
        auto &button = result.buttons[i];
        button.x = x - button.width;
        button.y = y + (dockHeight == 112 ? 50 : 0);
        if (button.visible) x -= button.width + 12;
    }
    return result;
}
}
