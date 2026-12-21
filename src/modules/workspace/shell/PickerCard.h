#pragma once

#include "DialogChrome.h"
#include "ThemedListBox.h"

namespace kiki::native::picker_card {

// Use the recessed list surface around each card, including the scrollbar gutter.
inline void background(const DRAWITEMSTRUCT &item, const tool_theme::Theme &theme) {
    const auto old = SetDCBrushColor(item.hDC, dialog_chrome::colors(theme).well);
    FillRect(item.hDC, &item.rcItem, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    SetDCBrushColor(item.hDC, old);
}

inline RECT draw(const DRAWITEMSTRUCT &item, const tool_theme::Theme &theme) {
    const auto dpi = dpi_scaling::forWindow(item.hwndItem);
    const auto px = [dpi](int n) { return dpi_scaling::pixels(dpi, n); };
    RECT card = item.rcItem;
    card.right -= themed_list_box::contentInset(item.hwndItem);
    InflateRect(&card, -px(4), -px(4));
    const bool selected = (item.itemState & ODS_SELECTED) != 0;
    ui_style::drawPanel(item.hDC, card, dpi, dialog_chrome::colors(theme).well,
                        selected ? theme.buttonPressed : theme.panel,
                        selected ? theme.accent : theme.edge, px(18), px(selected ? 2 : 1));
    return card;
}

inline void preview(const DRAWITEMSTRUCT &item, RECT box, const tool_theme::Theme &theme) {
    const auto dpi = dpi_scaling::forWindow(item.hwndItem);
    ui_style::drawPanel(item.hDC, box, dpi, (item.itemState & ODS_SELECTED) ? theme.buttonPressed : theme.panel,
                        theme.well, dialog_chrome::colors(theme).line, dpi_scaling::pixels(dpi, 14));
}

} // namespace kiki::native::picker_card
