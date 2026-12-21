#pragma once

#include "style/Style.h"
#include "style/Palette.h"
#include <algorithm>
#include <windows.h>
#include <windowsx.h>

namespace kiki::native::slim_scroll_bar {

// A narrow rounded thumb that widens on hover.
// Geometry is in device pixels; range values stay in the caller's units.
struct Colors {
    COLORREF background = tool_theme::kDefaultTheme.background;
    COLORREF rail = tool_theme::kDefaultTheme.panel;
    COLORREF thumb = tool_theme::kDefaultTheme.muted;
    COLORREF active = tool_theme::kDefaultTheme.accent;
};
struct Bar {
    RECT track{};
    int page = 1, total = 1, position = 0;
    bool horizontal = false, hovered = false, dragging = false;
    int grab = 0;

    int maximum() const { return std::max(0, total - page); }
    int length() const { return horizontal ? track.right - track.left : track.bottom - track.top; }
    int start() const { return horizontal ? track.left : track.top; }
    int coordinate(POINT p) const { return horizontal ? p.x : p.y; }
    RECT thumb(UINT dpi) const {
        RECT result = track;
        const int travel = std::max(0, length());
        const int size =
            std::min(travel, std::max(dpi_scaling::pixels(dpi, ui_style::scroll::minimumThumb),
                                      MulDiv(travel, std::min(page, total), std::max(1, total))));
        const int offset = maximum() ? MulDiv(travel - size, position, maximum()) : 0;
        if (horizontal) {
            result.left += offset;
            result.right = result.left + size;
        } else {
            result.top += offset;
            result.bottom = result.top + size;
        }
        return result;
    }
    void paint(HDC dc, UINT dpi, const Colors &colors) const {
        if (!maximum() || length() <= 0)
            return;
        const int saved = SaveDC(dc);
        SelectObject(dc, GetStockObject(NULL_PEN));
        const int railWidth = std::max(1, dpi_scaling::pixels(dpi, ui_style::scroll::railWidth));
        RECT rail = track;
        if (horizontal) {
            rail.top = (track.top + track.bottom - railWidth) / 2;
            rail.bottom = rail.top + railWidth;
        } else {
            rail.left = (track.left + track.right - railWidth) / 2;
            rail.right = rail.left + railWidth;
        }
        const auto rounded = [&](RECT r, COLORREF color) {
            HBRUSH brush = CreateSolidBrush(color);
            auto old = SelectObject(dc, brush);
            const int radius = std::min(r.right - r.left, r.bottom - r.top);
            RoundRect(dc, r.left, r.top, r.right, r.bottom, radius, radius);
            SelectObject(dc, old);
            DeleteObject(brush);
        };
        rounded(rail, colors.rail);
        RECT handle = thumb(dpi);
        const int inset = dpi_scaling::pixels(dpi, hovered || dragging ? ui_style::scroll::activeInset : ui_style::scroll::idleInset);
        InflateRect(&handle, horizontal ? 0 : -inset, horizontal ? -inset : 0);
        rounded(handle, hovered || dragging ? colors.active : colors.thumb);
        RestoreDC(dc, saved);
    }
    // Returns true only for pointer gestures owned by this rail.
    bool pointer(HWND window, UINT message, LPARAM lParam, int *next) {
        const POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        const UINT dpi = GetDpiForWindow(window);
        if (message == WM_LBUTTONDOWN && maximum() && PtInRect(&track, point)) {
            RECT handle = thumb(dpi);
            if (PtInRect(&handle, point)) {
                dragging = true;
                grab = coordinate(point) - (horizontal ? handle.left : handle.top);
                SetCapture(window);
            } else {
                *next = std::clamp(
                    position + (coordinate(point) < (horizontal ? handle.left : handle.top) ? -page
                                                                                            : page),
                    0, maximum());
            }
            InvalidateRect(window, &track, FALSE);
            return true;
        }
        if (message == WM_MOUSEMOVE) {
            if (dragging) {
                const RECT handle = thumb(dpi);
                const int travel = length() - (horizontal ? handle.right - handle.left
                                                          : handle.bottom - handle.top);
                *next =
                    travel > 0
                        ? std::clamp(MulDiv(coordinate(point) - start() - grab, maximum(), travel),
                                     0, maximum())
                        : 0;
                return true;
            }
            const bool over = maximum() && PtInRect(&track, point);
            if (over != hovered) {
                hovered = over;
                TRACKMOUSEEVENT event{sizeof(event), TME_LEAVE, window, 0};
                TrackMouseEvent(&event);
                InvalidateRect(window, &track, FALSE);
            }
        }
        if (message == WM_LBUTTONUP && dragging) {
            dragging = false;
            ReleaseCapture();
            InvalidateRect(window, &track, FALSE);
            return true;
        }
        if (message == WM_CAPTURECHANGED || message == WM_MOUSELEAVE) {
            if (message == WM_CAPTURECHANGED)
                dragging = false;
            hovered = false;
            InvalidateRect(window, &track, FALSE);
        }
        return false;
    }
};
} // namespace kiki::native::slim_scroll_bar
