#pragma once

#include "platform/windows/style/FormSurface.h"
#include "platform/windows/style/SetupSurface.h"
#include <string>

namespace kiki::native::progress_popup::guided {

inline constexpr int width = 640, height = 194, top = 158, barHeight = 12;

inline constexpr int standardTop = 202, standardHeight = 282;
inline RECT bar(HWND window, const RECT &client, bool setup = true) {
    const auto px = [&](int n) { return dpi_scaling::scaled(window, n); };
    const auto inset = px(setup ? ui_style::setup::inset : ui_style::surface_style::dialog::margin);
    const int y = setup ? top : standardTop;
    return {inset, px(y), client.right-inset, px(y+barHeight)};
}

// A worker can report a filename and progress in the same string.
inline void paintDetail(HDC dc, RECT area, const std::wstring &detail, HFONT font, COLORREF ink) {
    const int saved = SaveDC(dc);
    SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, ink);
    constexpr UINT flags = DT_LEFT | DT_WORDBREAK | DT_NOPREFIX;
    RECT measure = area;
    DrawTextW(dc, detail.c_str(), -1, &measure, flags | DT_CALCRECT);
    area.top += std::max(0L, (area.bottom-measure.bottom)/2);
    DrawTextW(dc, detail.c_str(), -1, &area, flags | DT_EDITCONTROL | DT_END_ELLIPSIS);
    RestoreDC(dc, saved);
}

inline bool paint(HWND window, HDC dc, const RECT &client, tool_theme::Theme theme,
                  const std::wstring &title, const std::wstring &phase,
                  const std::wstring &detail, HFONT font, const RECT &filled) {
    const auto c = ui_style::surface_style::colors(theme);
    const auto dpi = dpi_scaling::forWindow(window);
    if (!ui_style::drawControl(dc, client, dpi, c.bottom, [&](auto &s, float w, float) {
        ui_style::setup::header(s, w, c, ui_style::setup::Mark::Support, title, phase);
    })) return false;

    const auto track = bar(window, client);
    paintDetail(dc, {track.left, dpi_scaling::pixels(dpi, ui_style::setup::headerHeight),
                     track.right, track.top - dpi_scaling::pixels(dpi, 12)}, detail, font, c.text);
    theme.background = c.bottom;
    theme.well = c.well;
    theme.edge = c.line;
    theme.accent = c.accent;
    ui_style::form::progress(dc, window, track, filled, theme);
    return true;
}

} // namespace kiki::native::progress_popup::guided
