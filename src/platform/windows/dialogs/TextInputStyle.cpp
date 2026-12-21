#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include "TextInputStyle.h"
#include "../style/FormSurface.h"
#include "platform/windows/SlimScrollBar.h"
#include "platform/windows/WindowRedrawBatch.h"
#include "platform/windows/BufferedWindowPaint.h"
#include <commctrl.h>
#include <uxtheme.h>

namespace kiki::native::text_input_style {

int fontHeight(HWND edit) {
    HDC dc = GetDC(edit);
    if (!dc) return dpi_scaling::scaled(edit, ui_style::font::bodyPixels);
    auto font = reinterpret_cast<HFONT>(SendMessageW(edit, WM_GETFONT, 0, 0));
    auto previous = font ? SelectObject(dc, font) : nullptr;
    TEXTMETRICW metrics{};
    GetTextMetricsW(dc, &metrics);
    if (previous) SelectObject(dc, previous);
    ReleaseDC(edit, dc);
    return std::max(1L, metrics.tmHeight);
}
namespace detail {
constexpr UINT_PTR kSubclass = 0x4b454449;
struct State {
    tool_theme::Theme theme = tool_theme::kDefaultTheme;
    slim_scroll_bar::Bar scrollbar;
    bool multiline = false, slim = false, combo = false, redrawEnabled = true;
    int lineHeight = 16, wheel = 0, trailingSpace = 0;
};
inline void update(HWND edit, State &state, bool layout) {
    RECT client{};
    GetClientRect(edit, &client);
    if (layout) {
        state.lineHeight = fontHeight(edit);
        if (state.multiline) {
            RECT text{dpi_scaling::scaled(edit, ui_style::field::paddingX),
                      dpi_scaling::scaled(edit, ui_style::field::paddingY),
                      client.right - dpi_scaling::scaled(edit, ui_style::field::paddingX +
                          (state.slim ? ui_style::scroll::width : 0)),
                      client.bottom - dpi_scaling::scaled(edit, ui_style::field::paddingY)};
            text.right = std::max(text.left + 1, text.right);
            text.bottom = std::max(text.top + 1, text.bottom);
            SendMessageW(edit, EM_SETRECTNP, 0, reinterpret_cast<LPARAM>(&text));
        } else {
            const int margin = dpi_scaling::scaled(edit, ui_style::field::paddingX);
            SendMessageW(edit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                         MAKELPARAM(margin, margin + dpi_scaling::scaled(edit, state.trailingSpace)));
        }
    }
    if (state.slim) {
        RECT text{};
        SendMessageW(edit, EM_GETRECT, 0, reinterpret_cast<LPARAM>(&text));
        state.scrollbar.page = std::max(1L, (text.bottom - text.top) / state.lineHeight);
        state.scrollbar.total = static_cast<int>(SendMessageW(edit, EM_GETLINECOUNT, 0, 0));
        state.scrollbar.position =
            std::clamp(static_cast<int>(SendMessageW(edit, EM_GETFIRSTVISIBLELINE, 0, 0)), 0,
                       state.scrollbar.maximum());
        state.scrollbar.track = {client.right - dpi_scaling::scaled(edit, ui_style::scroll::width + ui_style::scroll::outerInset),
                                 dpi_scaling::scaled(edit, ui_style::field::paddingY),
                                 client.right - dpi_scaling::scaled(edit, ui_style::scroll::outerInset),
                                 client.bottom - dpi_scaling::scaled(edit, ui_style::field::paddingY)};
    }
}
// Ask the same parent WM_CTLCOLOR handler as native EDIT painting. This keeps
// client and nonclient padding identical, including palette changes and read-only fields.
HBRUSH fieldBrush(HWND edit, HDC dc) {
    const auto style = GetWindowLongPtrW(edit, GWL_STYLE);
    const UINT message = (style & ES_READONLY) || !IsWindowEnabled(edit)
        ? WM_CTLCOLORSTATIC : WM_CTLCOLOREDIT;
    auto brush = reinterpret_cast<HBRUSH>(SendMessageW(GetParent(edit), message,
        reinterpret_cast<WPARAM>(dc), reinterpret_cast<LPARAM>(edit)));
    return brush ? brush : GetSysColorBrush(COLOR_WINDOW);
}
void paintPadding(HWND edit, HDC dc) {
    RECT client{}, text{};
    GetClientRect(edit, &client);
    SendMessageW(edit, EM_GETRECT, 0, reinterpret_cast<LPARAM>(&text));
    const int saved = SaveDC(dc);
    // Native multiline EDIT paints its text rectangle, leaving the padded
    // perimeter to the parent. Keep that perimeter and the scroll gutter on
    // the same field surface instead of exposing disconnected color strips.
    ExcludeClipRect(dc, text.left, text.top, text.right, text.bottom);
    FillRect(dc, &client, fieldBrush(edit, dc));
    RestoreDC(dc, saved);
}
inline void paintScroll(HWND edit, HDC dc, State &state) {
    update(edit, state, false);
    HBRUSH brush = fieldBrush(edit, dc);
    FillRect(dc, &state.scrollbar.track, brush);
    state.scrollbar.paint(dc, dpi_scaling::forWindow(edit),
                          {state.theme.panel, state.theme.button, state.theme.muted, state.theme.accent});
}
LRESULT paintClient(HWND edit, HDC dc, LPARAM flags, State &state) {
    RECT client{};
    GetClientRect(edit, &client);
    FillRect(dc, &client, fieldBrush(edit, dc));
    // EDIT clips printing to its text area; padding and the rail use the full client.
    const int saved = SaveDC(dc);
    const auto result = DefSubclassProc(edit, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), flags);
    if (saved) RestoreDC(dc, saved);
    paintPadding(edit, dc);
    paintScroll(edit, dc, state);
    return result;
}

inline LRESULT CALLBACK procedure(HWND edit, UINT message, WPARAM wParam, LPARAM lParam,
                                  UINT_PTR id, DWORD_PTR data) {
    auto *state = reinterpret_cast<State *>(data);
    if (message == WM_NCDESTROY) {
        RemoveWindowSubclass(edit, procedure, id);
        delete state;
        return DefSubclassProc(edit, message, wParam, lParam);
    }
    if (message == WM_STYLECHANGING && state->slim && static_cast<int>(wParam) == GWL_STYLE)
        reinterpret_cast<STYLESTRUCT *>(lParam)->styleNew &= ~WS_VSCROLL;
    // A single-line field owns its whole frame: the control carries no
    // WS_BORDER (apply strips it), so the frame is one edge-coloured line
    // around the field, identical whether or not it has focus, and the
    // text line sits centred inside it.
    if (message == WM_NCCALCSIZE && !state->multiline && !state->combo) {
        const auto result = DefSubclassProc(edit, message, wParam, lParam);
        auto *client = wParam ? &reinterpret_cast<NCCALCSIZE_PARAMS *>(lParam)->rgrc[0]
                              : reinterpret_cast<RECT *>(lParam);
        const int border = ui_style::field::border;
        const int inset = std::max<long>(border, (client->bottom - client->top - fontHeight(edit)) / 2);
        client->left += border;
        client->right -= border;
        client->top += inset;
        client->bottom -= inset;
        return result;
    }
    // The padded area remains part of the editable field for mouse input.
    if (message == WM_NCHITTEST && !state->multiline && !state->combo)
        return HTCLIENT;
    if (message == WM_NCPAINT && !state->multiline && !state->combo) {
        // Painted here rather than by the control: the themed edit border
        // changed with hover and focus and drew a second line along the
        // centred text area. Everything outside the text line is field
        // colour with one edge line around the outside.
        RECT outer{}, client{};
        GetWindowRect(edit, &outer);
        GetClientRect(edit, &client);
        MapWindowPoints(edit, nullptr, reinterpret_cast<POINT *>(&client), 2);
        OffsetRect(&client, -outer.left, -outer.top);
        OffsetRect(&outer, -outer.left, -outer.top);
        HDC dc = GetWindowDC(edit);
        if (!dc) return 0;
        ExcludeClipRect(dc, client.left, client.top, client.right, client.bottom);
        const auto brush = fieldBrush(edit, dc);
        LOGBRUSH field{};
        if (GetObjectW(brush, sizeof(field), &field) && field.lbStyle == BS_SOLID) {
            const UINT dpi = dpi_scaling::forWindow(edit);
            ui_style::drawPanel(dc, outer, dpi, state->theme.background, field.lbColor,
                state->theme.edge, dpi_scaling::pixels(dpi, 2 * ui_style::form::corner));
        } else {
            FillRect(dc, &outer, brush);
            SetDCBrushColor(dc, state->theme.edge);
            FrameRect(dc, &outer, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        }
        ReleaseDC(edit, dc);
        return 0;
    }
    if (message == WM_SETREDRAW) {
        state->redrawEnabled = wParam != FALSE;
        return DefSubclassProc(edit, message, wParam, lParam);
    }
    if (state->slim) {
        if (message == WM_PAINT) {
            if (!state->redrawEnabled) {
                ValidateRect(edit, nullptr);
                return 0;
            }
            paintBufferedWindow(edit, [&](HDC dc, const RECT &) {
                paintClient(edit, dc, PRF_CLIENT, *state);
            });
            return 0;
        }
        if (message == WM_PRINTCLIENT)
            return paintClient(edit, reinterpret_cast<HDC>(wParam), lParam, *state);
        if (message == WM_ERASEBKGND) return 1;
        if (message == EM_LINESCROLL || message == EM_SCROLLCARET ||
            message == WM_HSCROLL || message == WM_VSCROLL ||
            message == WM_KEYDOWN || message == WM_CHAR || message == WM_SETTEXT ||
            message == EM_REPLACESEL) {
            const WindowRedrawBatch redraw(edit, state->redrawEnabled);
            const auto result = DefSubclassProc(edit, message, wParam, lParam);
            update(edit, *state, false);
            return result;
        }
        int next = state->scrollbar.position;
        if (state->scrollbar.pointer(edit, message, lParam, &next)) {
            if (next != state->scrollbar.position)
                SendMessageW(edit, EM_LINESCROLL, 0, next - state->scrollbar.position);
            return 0;
        }
        if (message == WM_MOUSEWHEEL) {
            state->wheel += GET_WHEEL_DELTA_WPARAM(wParam);
            const int steps = state->wheel / WHEEL_DELTA;
            state->wheel %= WHEEL_DELTA;
            if (steps) SendMessageW(edit, EM_LINESCROLL, 0, -steps * 3);
            return 0;
        }
    }
    // Native EDIT printing leaves the supplied DC clipped to its text area.
    // Restore the caller's state before painting padding and the scroll gutter.
    const int printState = state->multiline && message == WM_PRINTCLIENT
        ? SaveDC(reinterpret_cast<HDC>(wParam)) : 0;
    const auto result = DefSubclassProc(edit, message, wParam, lParam);
    if (printState) RestoreDC(reinterpret_cast<HDC>(wParam), printState);
    if (message == WM_PAINT && state->multiline) {
        HDC dc = GetDC(edit);
        paintPadding(edit, dc);
        ReleaseDC(edit, dc);
    } else if (message == WM_PRINTCLIENT && state->multiline) {
        paintPadding(edit, reinterpret_cast<HDC>(wParam));
    } else if (message == WM_SIZE || message == WM_SETFONT ||
               message == WM_DPICHANGED_AFTERPARENT) {
        update(edit, *state, true);
        if (!state->multiline && message != WM_SIZE)
            SetWindowPos(edit, nullptr, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE |
                             SWP_FRAMECHANGED);
        InvalidateRect(edit, nullptr, FALSE);
    }
    return result;
}
} // namespace detail

// Applying padding never changes wrapping or native scrollbar styles.
void apply(HWND edit) {
    wchar_t name[32]{};
    if (!edit || !GetClassNameW(edit, name, 32) || _wcsicmp(name, L"EDIT")) return;
    DWORD_PTR data = 0;
    if (GetWindowSubclass(edit, detail::procedure, detail::kSubclass, &data)) {
        detail::update(edit, *reinterpret_cast<detail::State *>(data), true);
    } else {
        auto *state = new detail::State{};
        wchar_t parentClass[32]{};
        GetClassNameW(GetParent(edit), parentClass, 32);
        state->combo = _wcsicmp(parentClass, L"COMBOBOX") == 0;
        state->multiline = (GetWindowLongPtrW(edit, GWL_STYLE) & ES_MULTILINE) != 0;
        if (!state->multiline && !state->combo) {
            // The subclass draws the frame. The control must also have been
            // created without WS_BORDER (tool_chrome::addChild sees to it):
            // an edit clears that bit at creation and keeps painting its own
            // frame inside the client area, so stripping it here is only for
            // the client-edge styles and any later border requests.
            SetWindowLongPtrW(edit, GWL_STYLE,
                              GetWindowLongPtrW(edit, GWL_STYLE) & ~static_cast<LONG_PTR>(WS_BORDER));
            SetWindowLongPtrW(edit, GWL_EXSTYLE,
                              GetWindowLongPtrW(edit, GWL_EXSTYLE) &
                                  ~static_cast<LONG_PTR>(WS_EX_CLIENTEDGE | WS_EX_STATICEDGE));
            // The visual-style edit also paints a focused-state border inside
            // its text area; without a theme, focus changes only the caret.
            SetWindowTheme(edit, L"", L"");
        }
        if (!SetWindowSubclass(edit, detail::procedure, detail::kSubclass,
                               reinterpret_cast<DWORD_PTR>(state))) {
            delete state;
            return;
        }
        detail::update(edit, *state, true);
    }
    SetWindowPos(edit, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    InvalidateRect(edit, nullptr, TRUE);
}
void useSlimScrollBar(HWND edit) {
    apply(edit);
    DWORD_PTR data = 0;
    if (GetWindowSubclass(edit, detail::procedure, detail::kSubclass, &data)) {
        auto &state = *reinterpret_cast<detail::State *>(data);
        state.slim = state.multiline;
        if (state.slim) {
            // Keep WS_HSCROLL and ES_AUTOHSCROLL for wide log/byte viewers.
            SetWindowLongPtrW(edit, GWL_STYLE, GetWindowLongPtrW(edit, GWL_STYLE) & ~WS_VSCROLL);
            ShowScrollBar(edit, SB_VERT, FALSE);
            SetWindowPos(edit, nullptr, 0, 0, 0, 0,
                SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        }
        detail::update(edit, state, true);
    }
}

void reserveTrailingSpace(HWND edit, int logicalPixels) {
    apply(edit);
    DWORD_PTR data = 0;
    if (GetWindowSubclass(edit, detail::procedure, detail::kSubclass, &data)) {
        auto &state = *reinterpret_cast<detail::State *>(data);
        state.trailingSpace = std::max(0, logicalPixels);
        detail::update(edit, state, true);
        InvalidateRect(edit, nullptr, FALSE);
    }
}

void setTheme(HWND edit, const tool_theme::Theme &theme) {
    DWORD_PTR data = 0;
    if (GetWindowSubclass(edit, detail::procedure, detail::kSubclass, &data))
        reinterpret_cast<detail::State *>(data)->theme = theme;
}

void place(HWND edit, int x, int y, int width, int height) {
    apply(edit);
    MoveWindow(edit, x, y, std::max(1, width), std::max(1, height), TRUE);
}

void applyToEditableComboBox(HWND comboBox) {
    COMBOBOXINFO info{};
    info.cbSize = sizeof(info);
    if (GetComboBoxInfo(comboBox, &info)) apply(info.hwndItem);
}
} // namespace kiki::native::text_input_style
