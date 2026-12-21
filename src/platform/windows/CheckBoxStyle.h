#pragma once

#include "BufferedWindowPaint.h"
#include "style/ControlSurface.h"
#include "DpiScaling.h"
#include <commctrl.h>
#include <windowsx.h>
#include <algorithm>
#include <string>

namespace kiki::native::check_box_style {

// Native checkbox input, state and accessibility; all painting uses caller palette tokens.
struct Colors {
    COLORREF background, field, pressed, accent, text, muted;
};

namespace detail {
constexpr UINT_PTR kCheckBoxSubclass = 4;

inline void paintCheckBox(HWND checkbox, HDC device, const Colors &theme) {
    const int saved = SaveDC(device);
    RECT bounds{};
    GetClientRect(checkbox, &bounds);
    HBRUSH background = CreateSolidBrush(theme.background);
    FillRect(device, &bounds, background);
    DeleteObject(background);
    const bool enabled = IsWindowEnabled(checkbox) != FALSE;
    const auto state = SendMessageW(checkbox, BM_GETSTATE, 0, 0);
    const auto checked = SendMessageW(checkbox, BM_GETCHECK, 0, 0);
    const int size = dpi_scaling::scaled(checkbox, ui_style::checkBox::size);
    RECT mark{bounds.left + 1, (bounds.bottom - size) / 2,
              bounds.left + size + 1, (bounds.bottom + size) / 2};
    const COLORREF edge = enabled ? theme.accent : theme.muted;
    const auto fill = state & BST_PUSHED ? theme.pressed : theme.field;
    const bool marked = checked != BST_UNCHECKED;
    const UINT dpi = dpi_scaling::forWindow(checkbox);
    RECT tile = mark;
    InflateRect(&tile, 1, 1);
    if (!ui_style::drawControl(device, tile, dpi, theme.background, [&](auto &s, float w, float h) {
        const auto ink = marked ? theme.background : edge;
        s.box(.5f, .5f, w-1, h-1, marked ? edge : fill, ui_style::checkBox::corner, edge);
        if (checked == BST_CHECKED) {
            s.line(w/2-4, h/2, w/2-1, h/2+3, ink, 2);
            s.line(w/2-1, h/2+3, w/2+4, h/2-3, ink, 2);
        } else if (marked) s.line(w/2-4, h/2, w/2+4, h/2, ink, 2);
    })) {
        UINT flags = checked == BST_INDETERMINATE ? DFCS_BUTTON3STATE : DFCS_BUTTONCHECK;
        if (marked) flags |= DFCS_CHECKED;
        if (!enabled) flags |= DFCS_INACTIVE;
        if (state & BST_PUSHED) flags |= DFCS_PUSHED;
        DrawFrameControl(device, &mark, DFC_BUTTON, flags);
    }
    // Native label drawing preserves mnemonic underlines and multiline wrapping.
    std::wstring text(static_cast<size_t>(GetWindowTextLengthW(checkbox)) + 1, L'\0');
    GetWindowTextW(checkbox, text.data(), static_cast<int>(text.size()));
    HFONT font = GetWindowFont(checkbox);
    if (font) SelectObject(device, font);
    SetBkMode(device, TRANSPARENT);
    SetTextColor(device, enabled ? theme.text : theme.muted);
    RECT label = bounds;
    label.left = mark.right + dpi_scaling::scaled(checkbox, ui_style::checkBox::gap);
    const auto uiState = SendMessageW(checkbox, WM_QUERYUISTATE, 0, 0);
    UINT format = DT_LEFT | ((uiState & UISF_HIDEACCEL) ? DT_HIDEPREFIX : 0);
    if (GetWindowLongPtrW(checkbox, GWL_STYLE) & BS_MULTILINE) {
        format |= DT_WORDBREAK;
        RECT measured = label;
        DrawTextW(device, text.c_str(), -1, &measured, format | DT_CALCRECT);
        label.top += std::max(0L, (label.bottom - label.top - (measured.bottom - measured.top)) / 2);
    } else {
        format |= DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;
    }
    DrawTextW(device, text.c_str(), -1, &label, format);
    if ((state & BST_FOCUS) && !(uiState & UISF_HIDEFOCUS)) {
        InflateRect(&label, -1, -1);
        DrawFocusRect(device, &label);
    }
    RestoreDC(device, saved);
}

inline LRESULT CALLBACK checkBoxSubclass(HWND checkbox, UINT message, WPARAM wParam,
                                  LPARAM lParam, UINT_PTR id, DWORD_PTR refData) {
    auto *theme = reinterpret_cast<Colors *>(refData);
    if (message == WM_PAINT) {
        // Present the background, Direct2D mark, label and focus cue together.
        paintBufferedWindow(checkbox, [&](HDC dc, const RECT &) {
            SendMessageW(checkbox, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT);
        });
        return 0;
    }
    if (message == WM_PRINTCLIENT) {
        paintCheckBox(checkbox, reinterpret_cast<HDC>(wParam), *theme);
        return 0;
    }
    if (message == WM_ERASEBKGND) return 1;
    if (message == WM_NCDESTROY) {
        RemoveWindowSubclass(checkbox, checkBoxSubclass, id);
        delete theme;
        return DefSubclassProc(checkbox, message, wParam, lParam);
    }
    const auto result = DefSubclassProc(checkbox, message, wParam, lParam);
    switch (message) {
        case BM_SETCHECK:
        case BM_SETSTATE:
        case WM_ENABLE:
        case WM_SETTEXT:
        case WM_SETFONT:
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
        case WM_UPDATEUISTATE:
        case WM_DPICHANGED_AFTERPARENT:
        case WM_THEMECHANGED:
            InvalidateRect(checkbox, nullptr, FALSE);
            break;
    }
    return result;
}
}  // namespace detail

inline void apply(HWND checkbox, const Colors &theme) {
    if (!checkbox) return;
    wchar_t className[32]{};
    GetClassNameW(checkbox, className, 32);
    if (_wcsicmp(className, L"BUTTON") != 0) return;
    const auto type = GetWindowLongPtrW(checkbox, GWL_STYLE) & BS_TYPEMASK;
    if (type != BS_CHECKBOX && type != BS_AUTOCHECKBOX &&
        type != BS_3STATE && type != BS_AUTO3STATE) return;
    DWORD_PTR data = 0;
    if (GetWindowSubclass(checkbox, detail::checkBoxSubclass, detail::kCheckBoxSubclass, &data)) {
        *reinterpret_cast<Colors *>(data) = theme;
    } else {
        auto *copy = new Colors(theme);
        if (!SetWindowSubclass(checkbox, detail::checkBoxSubclass, detail::kCheckBoxSubclass,
                               reinterpret_cast<DWORD_PTR>(copy))) delete copy;
    }
    InvalidateRect(checkbox, nullptr, FALSE);
}

}  // namespace kiki::native::check_box_style
