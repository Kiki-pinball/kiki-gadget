#pragma once

#include "style/Style.h"
#include "DpiScaling.h"

#include <algorithm>

namespace kiki::native::custom_window_chrome {

/* Preserve native window identity while allowing WM_NCCALCSIZE to give the
 * full client area to Kiki's custom-painted frame. */
constexpr DWORD kResizableWindowStyle =
    WS_POPUP | WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX |
    WS_MAXIMIZEBOX | WS_SYSMENU | WS_CLIPCHILDREN;

/* Owned utility windows such as progress popups keep the same custom frame
 * but cannot be resized or maximized. They can be minimized because their
 * owner is disabled while they show, so the popup itself is the only thing
 * the user can put away and bring back. */
constexpr DWORD kFixedSizeWindowStyle =
    WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;

/* Owned modal dialogs: fixed size, no minimize, closed by their own
 * buttons or Alt+F4. */
constexpr DWORD kModalDialogStyle =
    WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN;

inline bool setNativeTitle(HWND window, const wchar_t *title) {
    return window && title && SetWindowTextW(window, title) != FALSE;
}

/* One Segoe UI face for every custom-chrome window; the caller owns the
 * font and recreates it when the window's DPI changes. */
inline HFONT createScaledFont(UINT dpi, int points, int weight,
                              const wchar_t *face = kiki::native::ui_style::font::bodyFace) {
    return ui_style::createPointFont(dpi, points, weight, face);
}

/* Centers a window of the given pixel size over its owner and keeps it
 * inside the owner's monitor work area, so a popup never opens off screen
 * on a large or high-DPI display. Without an owner the primary screen is
 * the anchor. */
inline POINT centeredOverOwner(HWND owner, int width, int height) {
    RECT anchor{};
    if (!owner || !GetWindowRect(owner, &anchor))
        anchor = {0, 0, GetSystemMetrics(SM_CXSCREEN),
                  GetSystemMetrics(SM_CYSCREEN)};
    RECT work = anchor;
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    HMONITOR monitor = MonitorFromRect(&anchor, MONITOR_DEFAULTTONEAREST);
    if (monitor && GetMonitorInfoW(monitor, &info)) work = info.rcWork;
    const LONG x = std::clamp<LONG>(
        anchor.left + ((anchor.right - anchor.left) - width) / 2,
        work.left, std::max<LONG>(work.left, work.right - width));
    const LONG y = std::clamp<LONG>(
        anchor.top + ((anchor.bottom - anchor.top) - height) / 2,
        work.top, std::max<LONG>(work.top, work.bottom - height));
    return {x, y};
}

}  // namespace kiki::native::custom_window_chrome
