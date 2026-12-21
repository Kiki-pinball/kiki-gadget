#pragma once

#include <windows.h>

namespace kiki::native::dpi_scaling {

inline UINT normalized(UINT dpi) { return dpi ? dpi : USER_DEFAULT_SCREEN_DPI; }
inline UINT forWindow(HWND window) {
    return normalized(window ? GetDpiForWindow(window) : GetDpiForSystem());
}
inline int pixels(UINT dpi, int logical) {
    return MulDiv(logical, static_cast<int>(normalized(dpi)), USER_DEFAULT_SCREEN_DPI);
}
inline int logical(UINT dpi, int pixels) {
    return MulDiv(pixels, USER_DEFAULT_SCREEN_DPI, static_cast<int>(normalized(dpi)));
}
inline int scaled(HWND window, int logical) { return pixels(forWindow(window), logical); }
inline int fontHeight(UINT dpi, int points) {
    return -MulDiv(points, static_cast<int>(normalized(dpi)), 72);
}

// Always scale original logical bounds, never already-scaled control rectangles.
struct Bounds { int x, y, width, height; };
inline void place(HWND control, UINT dpi, Bounds bounds, bool repaint = false) {
    MoveWindow(control, pixels(dpi, bounds.x), pixels(dpi, bounds.y),
               pixels(dpi, bounds.width), pixels(dpi, bounds.height), repaint);
}
inline void applySuggestedBounds(HWND window, LPARAM lParam) {
    const auto *bounds = reinterpret_cast<const RECT *>(lParam);
    if (!bounds) return;
    SetWindowPos(window, nullptr, bounds->left, bounds->top,
                 bounds->right - bounds->left, bounds->bottom - bounds->top,
                 SWP_NOACTIVATE | SWP_NOZORDER);
}

}  // namespace kiki::native::dpi_scaling
