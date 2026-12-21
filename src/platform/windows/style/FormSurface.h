#pragma once

#include "SetupSurface.h"
#include "../DpiScaling.h"
#include <windowsx.h>
#include <initializer_list>
#include <optional>
#include <cstdint>

namespace kiki::native::ui_style::form {

inline constexpr int categoryHeight = 36;
inline constexpr int rowInset = 4;
inline constexpr int rowPadding = 16;
inline constexpr int corner = surface_style::launchpad::compactCorner;
inline constexpr int arrowWidth = 32;

struct Action { int id, width; };

// Order matches the dialog's existing command order, from left to right.
inline void placeActions(HWND window, std::initializer_list<Action> actions,
                         int margin = surface_style::margin, int height = 36, int footer = 58) {
    RECT client{};
    GetClientRect(window, &client);
    const auto dpi = dpi_scaling::forWindow(window);
    int right = dpi_scaling::logical(dpi, client.right) - margin;
    const int top = dpi_scaling::logical(dpi, client.bottom) - footer;
    for (auto it = actions.end(); it != actions.begin();) {
        const auto &action = *--it;
        right -= action.width;
        dpi_scaling::place(GetDlgItem(window, action.id), dpi, {right, top, action.width, height});
        right -= space::large;
    }
}

struct ChoiceIcon {
    std::optional<setup::Mark> mark;
    const surface_style::Colors &colors;
    bool selected;
    bool route;
};

inline bool choice(const DRAWITEMSTRUCT &item, UINT dpi, std::wstring_view title,
                   std::wstring_view detail, COLORREF background, COLORREF fill, COLORREF edge,
                   COLORREF ink, COLORREF secondary, bool compact = false, const ChoiceIcon *icon = nullptr) {
    if (!drawControl(item.hDC, item.rcItem, dpi, background, [&](auto &s, float w, float h) {
        constexpr float pad = ui_style::card::padding;
        s.box(.5f, .5f, w-1, h-1, fill, surface_style::actionCorner, edge);
        const float center = h/2;
        const float left = icon && icon->mark ? 62 : pad;
        const float width = w - left - (icon ? 40 : pad);
        if (icon) {
            if (icon->mark) setup::tile(s, *icon->mark, 32, center, icon->colors, 36);
            const auto x = w - 24;
            const auto color = icon->selected ? icon->colors.accent : secondary;
            if (icon->route) {
                s.line(x-3, center-5, x+2, center, color);
                s.line(x+2, center, x-3, center+5, color);
            } else {
                s.ellipse(x-7, center-7, 14, 14, color, 2);
                if (icon->selected) s.ellipse(x-4, center-4, 8, 8, color);
            }
        }
        s.text(left, detail.empty() ? center : center-(compact ? 9 : 11), title,
               compact ? 14 : surface_style::item, ink, true,
               DWRITE_TEXT_ALIGNMENT_LEADING, width, 13);
        s.text(left, center+(compact ? 9 : 12), detail, compact ? 12 : 14, secondary,
               false, DWRITE_TEXT_ALIGNMENT_LEADING, width, 12);
    })) return false;
    if (owner_draw_button::focusVisible(item)) {
        RECT focus = item.rcItem;
        const int inset = dpi_scaling::pixels(dpi, button::focusInset);
        InflateRect(&focus, -inset, -inset);
        DrawFocusRect(item.hDC, &focus);
    }
    return true;
}

inline void selectionBackground(Surface2D &s, float w, float h, COLORREF fill, COLORREF accent) {
    s.box(2, 2, w-4, h-4, fill, corner);
    s.line(5, 8, 5, h-8, accent, 2.5f);
}

inline void highlight(HWND window, HDC dc, RECT bounds, const tool_theme::Theme &theme) {
    if (drawControl(dc, bounds, GetDpiForWindow(window), theme.panel, [&](auto &s, float w, float h) {
        selectionBackground(s, w, h, theme.buttonPressed, theme.accent);
    })) return;
    const auto previous = SetDCBrushColor(dc, theme.buttonPressed);
    FillRect(dc, &bounds, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    SetDCBrushColor(dc, previous);
}

// The surrounding native list still owns scrolling, selection and keyboard input.
inline void selection(const DRAWITEMSTRUCT &item, std::wstring_view label,
                      const tool_theme::Theme &theme, bool navigation = false) {
    const UINT dpi = dpi_scaling::forWindow(item.hwndItem);
    const bool selected = (item.itemState & ODS_SELECTED) != 0;
    const auto background = navigation ? theme.background : theme.panel;
    const auto fill = selected ? theme.buttonPressed : background;
    const auto ink = (item.itemState & ODS_DISABLED) ? theme.muted : theme.text;
    const int pad = navigation ? rowPadding : field::paddingX;
    if (!drawControl(item.hDC, item.rcItem, dpi, background, [&](auto &s, float w, float h) {
        if (selected) selectionBackground(s, w, h, fill, theme.accent);
        s.text(pad, h/2, label, surface_style::secondary, ink, false,
               DWRITE_TEXT_ALIGNMENT_LEADING, w-2*pad, navigation ? 13 : 0);
    })) {
        const int saved = SaveDC(item.hDC);
        SetDCBrushColor(item.hDC, fill);
        FillRect(item.hDC, &item.rcItem, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        RECT text = item.rcItem;
        InflateRect(&text, -dpi_scaling::pixels(dpi, pad), 0);
        SetBkMode(item.hDC, TRANSPARENT);
        SetTextColor(item.hDC, ink);
        if (auto font = GetWindowFont(item.hwndItem)) SelectObject(item.hDC, font);
        DrawTextW(item.hDC, label.data(), static_cast<int>(label.size()), &text,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        RestoreDC(item.hDC, saved);
    }
    if (owner_draw_button::focusVisible(item)) {
        RECT focus = item.rcItem;
        const int inset = dpi_scaling::pixels(dpi, rowInset);
        InflateRect(&focus, -inset, -inset);
        DrawFocusRect(item.hDC, &focus);
    }
}

// Both determinate downloads and moving marquee segments use device-pixel bounds.
inline void progress(HDC dc, HWND window, RECT track, RECT filled, const tool_theme::Theme &theme) {
    const UINT dpi = dpi_scaling::forWindow(window);
    const float scale = dpi / 96.f;
    if (drawControl(dc, track, dpi, theme.background, [&](auto &s, float w, float h) {
        s.box(.5f, .5f, w-1, h-1, theme.well, h/2, theme.edge);
        const float length = (filled.right-filled.left)/scale;
        if (length > 0) s.box((filled.left-track.left)/scale, 0, length, h,
                              theme.accent, std::min(length, h)/2);
    })) return;
    const int diameter = track.bottom - track.top;
    fillSurface(dc, track, theme.well, theme.edge, diameter);
    if (filled.right > filled.left)
        fillSurface(dc, filled, theme.accent, theme.accent, diameter);
}

inline int progressWidth(int width, std::uint64_t done, std::uint64_t total) {
    if (width <= 0 || !total || !done) return 0;
    if (done >= total) return width;
    return std::min(width-1, static_cast<int>(width * (static_cast<double>(done) / total)));
}

inline void downloadProgress(HDC dc, HWND window, RECT track, const tool_theme::Theme &theme,
                             std::uint64_t done, std::uint64_t total) {
    RECT filled = track;
    filled.right = track.left + progressWidth(track.right-track.left, done, total);
    progress(dc, window, track, filled, theme);
}

inline void card(const DRAWITEMSTRUCT &item, RECT bounds, const tool_theme::Theme &theme,
                 bool selected, COLORREF status = CLR_INVALID) {
    const auto dpi = dpi_scaling::forWindow(item.hwndItem);
    const auto edge = status != CLR_INVALID ? status : selected ? theme.accent : theme.edge;
    drawPanel(item.hDC, bounds, dpi, theme.panel, selected ? theme.buttonPressed : theme.panel,
              edge, dpi_scaling::pixels(dpi, 2*surface_style::actionCorner),
              dpi_scaling::pixels(dpi, selected ? 2 : 1));
}

}  // namespace kiki::native::ui_style::form
