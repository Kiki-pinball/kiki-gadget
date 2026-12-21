#pragma once

#include "DialogChrome.h"
#include <array>

namespace kiki::native::download_browser {

// Keep the picker and its selection side by side as in the portable catalog.
// On small work areas use the full width for the existing detailed list.
struct Layout {
    RECT list{}, selection{}, track{};
    int statusTop{}, destinationTop{}, noticeTop{}, actionsTop{};
    int lineHeight{}, gap{}, margin{}, width{};

    Layout(HWND window, int listTop, int barHeight, bool destination) {
        RECT client{};
        GetClientRect(window, &client);
        const auto px = [window](int n) { return dpi_scaling::scaled(window, n); };
        margin = px(dialog_chrome::inset);
        gap = px(ui_style::space::medium);
        width = std::max(1L, client.right - 2*margin);
        lineHeight = px(20);
        actionsTop = client.bottom - px(dialog_chrome::footer);
        noticeTop = actionsTop - px(14) - lineHeight*2;
        destinationTop = noticeTop - gap/2 - lineHeight;
        statusTop = destinationTop - (destination ? lineHeight + gap/2 : 0);
        track = {margin, statusTop - gap - px(barHeight), client.right - margin, statusTop - gap};
        list = {margin, listTop, client.right - margin, std::max<LONG>(listTop + 1, track.top - gap)};
        if (width >= px(770) && list.bottom - list.top >= px(220)) {
            const int panel = std::min(px(334), width*32/100);
            selection = {list.right - panel, list.top, list.right, std::min(list.bottom, list.top + px(267))};
            list.right = selection.left - px(ui_style::space::large);
        }
    }

    void placeList(HWND window, int id) const {
        const auto control = GetDlgItem(window, id);
        MoveWindow(control, list.left, list.top, list.right - list.left, list.bottom - list.top, TRUE);
        tool_chrome::roundChildWindow(control, 2 * ui_style::surface_style::actionCorner);
    }

    void invalidateSelection(HWND window) const {
        if (!IsRectEmpty(&selection)) InvalidateRect(window, &selection, FALSE);
    }

    void frame(HWND window, HDC dc, const RECT &client, const tool_theme::Theme &theme, int id,
               std::wstring_view title, std::wstring_view description) const {
        dialog_chrome::paintHeader(window, dc, client, theme, title, description, 2);
        dialog_chrome::frameField(window, dc, id, theme);
        const int y = actionsTop - dpi_scaling::scaled(window, 12);
        dialog_chrome::rule(dc, {margin, y, client.right - margin, y + dpi_scaling::scaled(window, 1)}, theme);
    }
};

struct Fact { std::wstring_view label, value; };

inline void paintSelection(HWND window, HDC dc, RECT area, const tool_theme::Theme &theme, HFONT font,
                           std::wstring_view heading, std::wstring_view name,
                           const std::array<Fact, 3> &facts, ui_style::setup::Mark mark) {
    if (IsRectEmpty(&area)) return;
    const auto c = dialog_chrome::colors(theme);
    const auto dpi = dpi_scaling::forWindow(window);
    const auto px = [dpi](int n) { return dpi_scaling::pixels(dpi, n); };
    ui_style::toolPanel(window, dc, area, theme, c.well, c.line);
    const int left = area.left + px(14), right = area.right - px(14);
    RECT title{left, area.top + px(10), right, area.top + px(52)};
    if (!ui_style::drawControl(dc, title, dpi, c.well, [&](auto &s, float w, float h) {
        ui_style::setup::tile(s, mark, 18, h/2, c, 36);
        s.text(46, h/2, heading, ui_style::font::detailPixels, c.accent, true,
               DWRITE_TEXT_ALIGNMENT_LEADING, w - 46);
    })) ui_style::drawLabel(dc, title, dpi, heading, c.well, c.accent, ui_style::font::detailPixels, true);

    const int row = std::min<long>(px(45), (area.bottom - area.top - px(112)) / 3);
    int y = area.bottom - 3 * row;
    RECT text{left, title.bottom, right, y - px(4)};
    const int saved = SaveDC(dc);
    if (font) SelectObject(dc, font);
    SetTextColor(dc, c.text);
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, name.data(), static_cast<int>(name.size()), &text,
              DT_WORDBREAK | DT_END_ELLIPSIS | DT_EDITCONTROL | DT_NOPREFIX);
    RestoreDC(dc, saved);
    for (const auto &fact : facts) {
        dialog_chrome::rule(dc, {area.left + px(1), y, area.right - px(1), y + px(1)}, theme);
        const auto split = left + px(84);
        ui_style::drawLabel(dc, {left, y + px(1), split, y + row}, dpi, fact.label,
                            c.well, c.muted, ui_style::font::codePixels);
        ui_style::drawLabel(dc, {split, y + px(1), right, y + row}, dpi, fact.value,
                            c.well, c.text, ui_style::font::detailPixels, true, DWRITE_TEXT_ALIGNMENT_TRAILING);
        y += row;
    }
}

} // namespace kiki::native::download_browser
