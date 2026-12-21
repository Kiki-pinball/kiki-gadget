#pragma once

#include "ToolWindowChrome.h"
#include "platform/windows/style/FormSurface.h"
#include "platform/windows/style/SetupSurface.h"
#include <iterator>
#include <optional>

namespace kiki::native::dialog_chrome {
namespace style = ui_style::surface_style;
using ui_style::setup::Mark;
inline constexpr int headerHeight = ui_style::setup::headerHeight;
inline constexpr int inset = style::dialog::margin;
inline constexpr int footer = style::dialog::footer;
inline constexpr int actionHeight = style::dialog::actionHeight;

// The gradient ends at the same solid colour as native labels, checkboxes
// and edit corners. Keep the original palette on the owner for nested dialogs.
inline style::Colors colors(const tool_theme::Theme &theme) {
    auto c = style::colors(theme);
    c.bottom = theme.background;
    return c;
}

inline void paintHeader(HWND window, HDC dc, const RECT &client, const tool_theme::Theme &theme,
                        std::wstring_view title, std::wstring_view subtitle, int icons = 1,
                        std::optional<Mark> mark = {}) {
    const auto c = colors(theme);
    const auto dpi = dpi_scaling::forWindow(window);
    const auto old = SetDCBrushColor(dc, c.bottom);
    FillRect(dc, &client, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    SetDCBrushColor(dc, old);
    RECT header{0, 0, client.right, dpi_scaling::pixels(dpi, headerHeight)};
    const int reserve = inset + icons * (ui_style::window::iconSize + ui_style::window::gap);
    if (ui_style::drawControl(dc, header, dpi, c.bottom, [&](auto &s, float w, float h) {
        if (mark) {
            ui_style::setup::header(s, w, c, *mark, title, subtitle, reserve);
            return;
        }
        s.background(w, h, c);
        const float width = w - inset - reserve;
        s.text(inset, subtitle.empty() ? h/2 : 31, title, style::dialog::title, c.text, true,
               DWRITE_TEXT_ALIGNMENT_LEADING, width, ui_style::font::toolTitlePixels);
        s.text(inset, 63, subtitle, style::dialog::detail, c.muted, false,
               DWRITE_TEXT_ALIGNMENT_LEADING, width, ui_style::font::detailPixels);
    })) return;
    header.left = dpi_scaling::pixels(dpi, inset);
    header.right -= dpi_scaling::pixels(dpi, reserve);
    const LONG bottom = header.bottom;
    header.bottom = dpi_scaling::pixels(dpi, 48);
    ui_style::drawLabel(dc, header, dpi, title, c.bottom, c.text, style::dialog::title, true);
    header.top = header.bottom;
    header.bottom = bottom;
    ui_style::drawLabel(dc, header, dpi, subtitle, c.bottom, c.muted, style::dialog::detail);
}

inline void layoutCaption(HWND window, std::initializer_list<int> ids) {
    RECT client{};
    GetClientRect(window, &client);
    const auto dpi = dpi_scaling::forWindow(window);
    constexpr int size = ui_style::window::iconSize;
    int right = dpi_scaling::logical(dpi, client.right) - inset;
    for (auto it = ids.end(); it != ids.begin();) {
        const HWND button = GetDlgItem(window, *--it);
        if (!button) continue;
        right -= size;
        dpi_scaling::place(button, dpi, {right, (headerHeight-size)/2, size, size}, true);
        right -= ui_style::window::gap;
    }
}

inline void layoutActions(HWND window, std::initializer_list<ui_style::form::Action> actions) {
    ui_style::form::placeActions(window, actions, inset, actionHeight, footer);
}

inline void rule(HDC dc, RECT bounds, const tool_theme::Theme &theme) {
    if (IsRectEmpty(&bounds)) return;
    const auto old = SetDCBrushColor(dc, colors(theme).line);
    FillRect(dc, &bounds, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    SetDCBrushColor(dc, old);
}

// Frame the actual control bounds so fractional DPI rounding stays in sync.
inline void frameField(HWND window, HDC dc, int id, const tool_theme::Theme &theme) {
    const HWND field = GetDlgItem(window, id);
    RECT r{};
    if (!field || !GetWindowRect(field, &r) || IsRectEmpty(&r)) return;
    MapWindowPoints(nullptr, window, reinterpret_cast<POINT *>(&r), 2);
    const int stroke = dpi_scaling::scaled(window, ui_style::field::border);
    InflateRect(&r, stroke, stroke);
    ui_style::toolPanel(window, dc, r, theme, theme.panel, colors(theme).line);
}

inline LRESULT CALLBACK trackButton(HWND button, UINT message, WPARAM wp, LPARAM lp,
                                    UINT_PTR id, DWORD_PTR hot) {
    if (message == WM_MOUSEMOVE && !hot) {
        TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, button, 0};
        if (TrackMouseEvent(&track)) {
            SetWindowSubclass(button, trackButton, id, 1);
            InvalidateRect(button, nullptr, FALSE);
        }
    } else if (hot && (message == WM_MOUSELEAVE || message == WM_SHOWWINDOW || message == WM_ENABLE)) {
        SetWindowSubclass(button, trackButton, id, 0);
        InvalidateRect(button, nullptr, FALSE);
    } else if (message == WM_NCDESTROY) {
        RemoveWindowSubclass(button, trackButton, id);
    }
    return DefSubclassProc(button, message, wp, lp);
}

inline void watchButton(HWND button) {
    owner_draw_button::apply(button, true);
    SetWindowSubclass(button, trackButton, 1, 0);
}

inline bool hovered(HWND button) {
    DWORD_PTR hot = 0;
    return GetWindowSubclass(button, trackButton, 1, &hot) && hot != 0;
}

inline void watchButtons(HWND window) {
    EnumChildWindows(window, [](HWND child, LPARAM) -> BOOL {
        wchar_t name[16]{};
        GetClassNameW(child, name, 16);
        if (!lstrcmpiW(name, L"BUTTON") && (GetWindowLongPtrW(child, GWL_STYLE) & BS_TYPEMASK) == BS_OWNERDRAW) {
            watchButton(child);
        }
        return TRUE;
    }, 0);
}

inline void drawButton(const DRAWITEMSTRUCT *item, const tool_theme::Theme &theme,
                       tool_chrome::HeaderButtons buttons, int maximize = 0) {
    if (item->CtlType == ODT_BUTTON) {
        const int id = static_cast<int>(item->CtlID);
        auto c = colors(theme);
        const bool hot = hovered(item->hwndItem);
        if (id && (id == buttons.close || id == buttons.minimize || id == maximize || id == buttons.pin)) {
            using Icon = ui_style::WindowGlyph;
            const bool pinned = id == buttons.pin && tool_chrome::pinned(GetParent(item->hwndItem));
            const auto glyph = id == buttons.close ? Icon::Close : id == buttons.minimize ? Icon::Minimize :
                id == buttons.pin ? (pinned ? Icon::Pinned : Icon::Pin) :
                IsZoomed(GetParent(item->hwndItem)) ? Icon::Restore : Icon::Maximize;
            if (pinned) c.text = c.accent;
            if (item->itemState & ODS_DISABLED) c.text = c.muted;
            if (ui_style::setup::captionButton(*item, c, glyph, hot || pinned)) return;
            if (id == maximize) {
                tool_chrome::drawButton(item, theme, tool_theme::standardButton(theme, (item->itemState & ODS_SELECTED) != 0),
                    glyph == Icon::Restore ? tool_chrome::Glyph::Restore : tool_chrome::Glyph::Maximize, false);
                return;
            }
        } else {
            const bool primary = id && id == buttons.primary;
            if (primary) {
                HIGHCONTRASTW contrast{sizeof(HIGHCONTRASTW), 0, nullptr};
                if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) &&
                    (contrast.dwFlags & HCF_HIGHCONTRASTON)) {
                    c.accent = GetSysColor(COLOR_HIGHLIGHT);
                    c.well = GetSysColor(COLOR_HIGHLIGHTTEXT);
                } else if (theme.accent == style::dialog::purple.accent) {
                    c.accent = c.green;
                }
            }
            if (ui_style::setup::action(*item, c, primary, hot)) return;
        }
    }
    tool_chrome::drawStandardButton(item, theme, buttons);
}

// Preserve the existing dialog loop, control notifications and DPI ownership.
inline bool handleFrame(HWND window, UINT message, WPARAM wp, LPARAM lp,
                        const tool_chrome::ThemeBrushes &brushes,
                        tool_chrome::HeaderButtons buttons, LRESULT *result) {
    if (message == WM_NCHITTEST) {
        const int ids[] = {buttons.close, buttons.minimize};
        *result = tool_chrome::hitTest(window, lp, ids, std::size(ids), {false, headerHeight});
        return true;
    }
    if (message == WM_DRAWITEM) {
        drawButton(reinterpret_cast<const DRAWITEMSTRUCT *>(lp), brushes.theme(), buttons);
        *result = TRUE;
        return true;
    }
    return tool_chrome::handleOwnedDialogFrame(window, message, wp, lp, brushes, buttons, result);
}

inline void heading(const DRAWITEMSTRUCT &item, const tool_theme::Theme &theme) {
    wchar_t text[256]{};
    GetWindowTextW(item.hwndItem, text, static_cast<int>(std::size(text)));
    const auto c = colors(theme);
    const auto dpi = dpi_scaling::forWindow(item.hwndItem);
    const float end = ui_style::controlRenderer().textWidth(text, style::item, true) + ui_style::space::large;
    if (!ui_style::drawControl(item.hDC, item.rcItem, dpi, c.bottom, [&](auto &s, float w, float h) {
        s.text(0, h/2, text, style::item, c.text, true, DWRITE_TEXT_ALIGNMENT_LEADING, w);
        if (end < w) s.line(end, h/2, w, h/2, c.line, 1);
    })) ui_style::drawLabel(item.hDC, item.rcItem, dpi, text, c.bottom, c.text, style::item, true);
}

} // namespace kiki::native::dialog_chrome
