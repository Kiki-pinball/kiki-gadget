#pragma once

#include "modules/workspace/shell/DialogChrome.h"

namespace kiki::native::insider_artwork {

// The avatar editor and the game badge card have different surfaces behind the button.
inline void drawDownload(const DRAWITEMSTRUCT &item, const tool_theme::Theme &theme,
                         COLORREF background, bool installed = false, bool partial = false) {
    const bool disabled = item.itemState & ODS_DISABLED;
    const bool pressed = item.itemState & ODS_SELECTED;
    const bool hot = dialog_chrome::hovered(item.hwndItem);
    const bool focus = owner_draw_button::focusVisible(item);
    const auto fill = tool_theme::blendColor(background, theme.accent,
        disabled ? 5 : pressed ? 28 : hot ? 22 : installed || partial ? 0 : 12, 100);
    const auto ink = disabled || ((installed || partial) && !hot && !focus) ? theme.muted : theme.accent;
    const auto edge = disabled || ((installed || partial) && !hot && !focus) ? theme.edge : hot || focus ? theme.accent :
        tool_theme::blendColor(background, theme.accent, 55, 100);
    wchar_t label[80]{};
    GetWindowTextW(item.hwndItem, label, static_cast<int>(std::size(label)));
    if (ui_style::drawControl(item.hDC, item.rcItem, GetDpiForWindow(item.hwndItem), background,
            [&](auto &s, float w, float h) {
                s.box(.5f, .5f, w-1, h-1, fill, ui_style::surface_style::actionCorner, edge);
                if (focus) s.box(3, 3, w-6, h-6, fill, ui_style::surface_style::actionCorner-2, ink);
                ui_style::setup::mark(s, installed ? ui_style::setup::Mark::Complete :
                    partial ? ui_style::setup::Mark::Settings : ui_style::setup::Mark::Download, 22, h/2, ink, fill);
                s.text((w+28)/2, h/2, label, ui_style::surface_style::secondary,
                       disabled ? theme.muted : theme.text, true, DWRITE_TEXT_ALIGNMENT_CENTER, w-44, 11);
            })) return;
    auto surface = theme;
    surface.background = background;
    tool_chrome::drawButton(&item, surface, {fill, edge, ink}, tool_chrome::Glyph::Label, false);
}

} // namespace kiki::native::insider_artwork
