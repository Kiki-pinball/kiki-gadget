#pragma once

#include "ToolWindowTheme.h"
#include "platform/windows/BufferedWindowPaint.h"
#include "platform/windows/WindowRedrawBatch.h"
#include "platform/windows/style/Style.h"
#include "platform/windows/DpiScaling.h"
#include <commctrl.h>
#include <algorithm>
#include <windowsx.h>

namespace kiki::native::themed_list_box {

struct Scroll {
    RECT track{}, thumb{};
    int page = 1, maximum = 0, position = 0;
};

inline Scroll scroll(HWND list) {
    RECT client{};
    GetClientRect(list, &client);
    const int count = std::max(0, static_cast<int>(SendMessageW(list, LB_GETCOUNT, 0, 0)));
    const int row = std::max(1, static_cast<int>(SendMessageW(list, LB_GETITEMHEIGHT, 0, 0)));
    Scroll result;
    result.page = std::max(1L, client.bottom / row);
    result.maximum = std::max(0, count - result.page);
    result.position = std::clamp(static_cast<int>(SendMessageW(list, LB_GETTOPINDEX, 0, 0)), 0, result.maximum);
    const int inset = dpi_scaling::scaled(list, 7);
    result.track = {client.right - dpi_scaling::scaled(list, 18), inset,
                    client.right - dpi_scaling::scaled(list, 2), std::max<LONG>(inset, client.bottom - inset)};
    const int height = result.track.bottom - result.track.top;
    // A short viewport at high DPI still needs travel for dragging. Do not let
    // the preferred minimum thumb fill the entire track when content overflows.
    const int thumbLimit = result.maximum ? std::max(0, height - 1) : height;
    const int minimumThumb = std::min(height / 2, dpi_scaling::scaled(list, ui_style::scroll::minimumThumb));
    const int thumbHeight = std::min(thumbLimit, std::max(minimumThumb,
        count ? MulDiv(height, result.page, count) : height));
    result.thumb = result.track;
    result.thumb.top += result.maximum ? MulDiv(height - thumbHeight, result.position, result.maximum) : 0;
    result.thumb.bottom = result.thumb.top + thumbHeight;
    return result;
}

inline int contentInset(HWND list) {
    return scroll(list).maximum ? dpi_scaling::scaled(list, 20) : 0;
}

namespace detail {
inline constexpr UINT_PTR kSubclass = 0x4b4c4253;
struct State {
    tool_theme::Theme theme;
    bool hovered = false, dragging = false, updatingFrame = false, redrawEnabled = true;
    int grab = 0, wheel = 0;
};

inline void setPosition(HWND list, int position) {
    const auto range = scroll(list);
    position = std::clamp(position, 0, range.maximum);
    if (position != range.position) SendMessageW(list, LB_SETTOPINDEX, position, 0);
}

inline void invalidateRail(HWND list) {
    RECT area{};
    GetClientRect(list, &area);
    area.left = scroll(list).track.left;
    InvalidateRect(list, &area, FALSE);
}

inline void hideNativeScrollBar(HWND list, State &state) {
    if (!state.updatingFrame && (GetWindowLongPtrW(list, GWL_STYLE) & WS_VSCROLL)) {
        state.updatingFrame = true;
        ShowScrollBar(list, SB_VERT, FALSE);
        state.updatingFrame = false;
    }
}

inline void paint(HWND list, HDC dc, const State &state) {
    const auto range = scroll(list);
    if (!range.maximum) return;
    RECT well = range.track;
    well.top = 0;
    RECT client{};
    GetClientRect(list, &client);
    well.bottom = client.bottom;
    well.right = client.right;
    HBRUSH background = CreateSolidBrush(state.theme.panel);
    FillRect(dc, &well, background);
    DeleteObject(background);
    RECT thumb = range.thumb;
    InflateRect(&thumb, -dpi_scaling::scaled(list, state.hovered || state.dragging ? ui_style::scroll::activeInset : ui_style::scroll::idleInset), 0);
    HBRUSH brush = CreateSolidBrush(state.hovered || state.dragging ? state.theme.accent : state.theme.muted);
    auto oldBrush = SelectObject(dc, brush);
    auto oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
    HBRUSH rail = CreateSolidBrush(state.theme.button);
    SelectObject(dc, rail);
    const int railWidth = dpi_scaling::scaled(list, ui_style::scroll::railWidth);
    const int railLeft = (range.track.left + range.track.right - railWidth) / 2;
    RoundRect(dc, railLeft, range.track.top, railLeft + railWidth, range.track.bottom, railWidth, railWidth);
    SelectObject(dc, brush);
    DeleteObject(rail);
    const int radius = thumb.right - thumb.left;
    RoundRect(dc, thumb.left, thumb.top, thumb.right, thumb.bottom, radius, radius);
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
    DeleteObject(brush);
}

inline LRESULT paintClient(HWND list, HDC dc, LPARAM flags, const State &state) {
    RECT client{};
    GetClientRect(list, &client);
    HBRUSH background = CreateSolidBrush(state.theme.panel);
    FillRect(dc, &client, background);
    DeleteObject(background);
    // Native horizontal scrolling changes the DC origin and clipping. The rail
    // remains anchored to the client, outside that scrolled coordinate system.
    const int saved = SaveDC(dc);
    const auto result = DefSubclassProc(list, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), flags);
    if (saved) RestoreDC(dc, saved);
    paint(list, dc, state);
    return result;
}

inline LRESULT CALLBACK procedure(HWND list, UINT message, WPARAM wParam,
                                   LPARAM lParam, UINT_PTR id, DWORD_PTR data) {
    auto *state = reinterpret_cast<State *>(data);
    switch (message) {
    case WM_STYLECHANGING:
        if (static_cast<int>(wParam) == GWL_STYLE) {
            auto *style = reinterpret_cast<STYLESTRUCT *>(lParam);
            style->styleNew &= ~WS_VSCROLL;
        }
        break;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        const auto range = scroll(list);
        const POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        if (range.maximum && PtInRect(&range.track, point)) {
            SetFocus(list);
            if (PtInRect(&range.thumb, point)) {
                state->dragging = true;
                state->grab = point.y - range.thumb.top;
                SetCapture(list);
            } else setPosition(list, range.position + (point.y < range.thumb.top ? -range.page : range.page));
            invalidateRail(list);
            return 0;
        }
        break;
    }
    case WM_MOUSEMOVE: {
        const auto range = scroll(list);
        const POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        if (state->dragging) {
            const int travel = (range.track.bottom - range.track.top) - (range.thumb.bottom - range.thumb.top);
            if (travel > 0) setPosition(list, MulDiv(point.y - state->grab - range.track.top, range.maximum, travel));
            return 0;
        }
        const bool hovered = range.maximum && PtInRect(&range.track, point);
        if (hovered != state->hovered) {
            state->hovered = hovered;
            invalidateRail(list);
            TRACKMOUSEEVENT tracking{sizeof(tracking), TME_LEAVE, list, 0};
            TrackMouseEvent(&tracking);
        }
        break;
    }
    case WM_MOUSELEAVE:
        state->hovered = false;
        invalidateRail(list);
        break;
    case WM_LBUTTONUP:
        if (state->dragging) {
            state->dragging = false;
            ReleaseCapture();
            invalidateRail(list);
            return 0;
        }
        break;
    case WM_CAPTURECHANGED:
        state->dragging = false;
        invalidateRail(list);
        break;
    case WM_MOUSEWHEEL: {
        state->wheel += GET_WHEEL_DELTA_WPARAM(wParam);
        const int steps = state->wheel / WHEEL_DELTA;
        state->wheel %= WHEEL_DELTA;
        UINT lines = 3;
        SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
        const auto range = scroll(list);
        setPosition(list, range.position - steps * (lines == WHEEL_PAGESCROLL ? range.page : static_cast<int>(lines)));
        return 0;
    }
    case WM_SETREDRAW:
        state->redrawEnabled = wParam != FALSE;
        return DefSubclassProc(list, message, wParam, lParam);
    case LB_SETTOPINDEX:
    case LB_SETCURSEL:
    case WM_KEYDOWN:
    case WM_CHAR:
    case WM_VSCROLL:
    case WM_HSCROLL: {
        // LISTBOX otherwise scrolls existing screen pixels, including our rail,
        // and can expose its native scrollbar before the custom frame is ready.
        const WindowRedrawBatch redraw(list, state->redrawEnabled);
        const auto result = DefSubclassProc(list, message, wParam, lParam);
        hideNativeScrollBar(list, *state);
        return result;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        if (!state->redrawEnabled) {
            ValidateRect(list, nullptr);
            return 0;
        }
        paintBufferedWindow(list, [&](HDC dc, const RECT &) {
            paintClient(list, dc, PRF_CLIENT, *state);
        });
        return 0;
    case WM_PRINTCLIENT:
        return paintClient(list, reinterpret_cast<HDC>(wParam), lParam, *state);
    case WM_NCDESTROY:
        RemoveWindowSubclass(list, procedure, id);
        delete state;
        return DefSubclassProc(list, message, wParam, lParam);
    }
    const auto result = DefSubclassProc(list, message, wParam, lParam);
    switch (message) {
    case WM_SIZE:
    case LB_ADDSTRING: case LB_INSERTSTRING: case LB_DELETESTRING: case LB_RESETCONTENT:
    case LB_SETITEMHEIGHT: case WM_LBUTTONDOWN: case WM_LBUTTONUP:
        hideNativeScrollBar(list, *state);
        InvalidateRect(list, nullptr, FALSE);
        break;
    }
    return result;
}
}  // namespace detail

inline void setTheme(HWND list, const tool_theme::Theme &theme) {
    DWORD_PTR data = 0;
    if (GetWindowSubclass(list, detail::procedure, detail::kSubclass, &data))
        reinterpret_cast<detail::State *>(data)->theme = theme;
}

inline void apply(HWND list, const tool_theme::Theme &theme) {
    wchar_t kind[32]{};
    if (!list || !GetClassNameW(list, kind, 32) || _wcsicmp(kind, L"LISTBOX") ||
        (GetWindowLongPtrW(list, GWL_STYLE) & (LBS_MULTICOLUMN | LBS_OWNERDRAWVARIABLE))) return;
    DWORD_PTR data = 0;
    if (GetWindowSubclass(list, detail::procedure, detail::kSubclass, &data))
        reinterpret_cast<detail::State *>(data)->theme = theme;
    else {
        auto *state = new detail::State{theme};
        if (!SetWindowSubclass(list, detail::procedure, detail::kSubclass, reinterpret_cast<DWORD_PTR>(state))) {
            delete state;
            return;
        }
    }
    SetWindowLongPtrW(list, GWL_STYLE, GetWindowLongPtrW(list, GWL_STYLE) & ~WS_VSCROLL);
    SetWindowPos(list, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    InvalidateRect(list, nullptr, FALSE);
}
}  // namespace kiki::native::themed_list_box
