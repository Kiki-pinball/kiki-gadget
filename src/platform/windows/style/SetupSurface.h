#pragma once

#include "ControlSurface.h"
#include "SetupMark.h"

namespace kiki::native::ui_style::setup {

using surface_style::Colors;
inline constexpr int inset = surface_style::margin, headerHeight = 88;
inline constexpr int footer = inset + surface_style::actionHeight;

// The same small marks identify a task on the welcome screen and in its dialog.
// All coordinates are device independent, relative to the centre of the mark.
inline void mark(Surface2D &s, Mark kind, float x, float y, COLORREF ink, COLORREF ground) {
    switch (kind) {
    case Mark::Pinball:
        s.ellipse(x-4, y-10, 9, 9, ink);
        s.ellipse(x-2, y-8, 2.5f, 2.5f, ground);
        for (int d : {-1, 1}) {
            s.line(x+11*d, y+4, x+3*d, y+9, ink, 4);
            s.ellipse(x+11*d-3, y+1, 6, 6, ink);
            s.ellipse(x+11*d-1, y+3, 2, 2, ground);
        }
        break;
    case Mark::Folder:
        s.box(x-11, y-8, 10, 8, ink, 2);
        s.box(x-11, y-5, 22, 13, ink, 2);
        s.line(x-8, y-2, x+8, y-2, ground);
        break;
    case Mark::Monitor:
        s.box(x-11, y-8, 22, 14, ink, 2);
        s.box(x-9, y-6, 18, 10, ground, 1);
        s.line(x, y+6, x, y+9, ink, 2);
        s.line(x-5, y+9, x+5, y+9, ink, 2);
        break;
    case Mark::Support:
        s.box(x-8, y-4, 16, 10, ink, 3);
        s.line(x-10, y-4, x+10, y-4, ink, 2);
        for (int d : {-1, 1}) s.line(x+4*d, y-9, x+4*d, y-4, ink, 2);
        s.line(x, y+5, x, y+10, ink, 2);
        break;
    case Mark::Download:
        s.line(x, y-10, x, y+3, ink, 2);
        for (int d : {-1, 1}) s.line(x, y+3, x+5*d, y-2, ink, 2);
        s.line(x-9, y+8, x+9, y+8, ink, 2);
        break;
    case Mark::Archive:
        s.box(x-8, y-5, 16, 13, ground, 2, ink);
        s.box(x-10, y-8, 20, 5, ink, 1);
        s.line(x-2, y+1, x+2, y+1, ink, 2);
        break;
    case Mark::Save:
        s.box(x-8, y-8, 16, 16, ink, 2);
        s.box(x-4, y-8, 8, 5, ground, 1);
        s.box(x-5, y+1, 10, 6, ground, 1);
        break;
    case Mark::Warning:
        s.ellipse(x-10, y-10, 20, 20, ink, 2);
        s.line(x, y-5, x, y+1, ink, 2);
        s.ellipse(x-1.25f, y+4, 2.5f, 2.5f, ink);
        break;
    case Mark::Search:
        s.ellipse(x-9, y-9, 14, 14, ink, 2);
        s.line(x+3, y+3, x+10, y+10, ink, 2.5f);
        break;
    case Mark::Settings:
        for (int row : {-1, 0, 1}) {
            const float cy = y+row*7, cx = x+(row ? -4 : 4);
            s.line(x-10, cy, x+10, cy, ink, 2);
            s.ellipse(cx-3, cy-3, 6, 6, ink);
            s.ellipse(cx-1, cy-1, 2, 2, ground);
        }
        break;
    case Mark::Later:
        s.ellipse(x-10, y-10, 20, 20, ink, 2);
        s.line(x, y-6, x, y, ink, 2);
        s.line(x, y, x+5, y+3, ink, 2);
        break;
    case Mark::Complete:
        s.ellipse(x-11, y-11, 22, 22, ink);
        s.line(x-5, y, x-1, y+4, ground, 2);
        s.line(x-1, y+4, x+6, y-4, ground, 2);
        break;
    }
}

inline void tile(Surface2D &s, Mark kind, float x, float y, const Colors &c, float size = 48) {
    const auto ink = kind == Mark::Warning ? c.snooze : c.accent;
    const auto fill = kind == Mark::Warning ? tool_theme::blendColor(c.well, ink, 14, 100) : c.group;
    s.box(x-size/2, y-size/2, size, size, fill, size/3);
    mark(s, kind, x, y, ink, fill);
}

inline void header(Surface2D &s, float width, const Colors &c, Mark kind,
                   std::wstring_view title, std::wstring_view subtitle, int reserved = 68) {
    s.background(width, headerHeight, c);
    tile(s, kind, inset+24, 44, c);
    constexpr float left = inset+62;
    const float available = width-left-reserved;
    s.text(left, 31, title, font::headingPixels, c.text, true, DWRITE_TEXT_ALIGNMENT_LEADING, available, 17);
    s.text(left, 58, subtitle, surface_style::secondary, c.muted, false,
           DWRITE_TEXT_ALIGNMENT_LEADING, available, 13);
}

// Continue the header's vertical gradient behind the native caption button.
inline bool captionButton(const DRAWITEMSTRUCT &item, const Colors &c, WindowGlyph glyph, bool hover) {
    const float scale = dpi_scaling::forWindow(item.hwndItem)/96.f;
    const float w = (item.rcItem.right-item.rcItem.left)/scale;
    const float h = (item.rcItem.bottom-item.rcItem.top)/scale;
    const float top = (headerHeight-h)/2;
    return controlRenderer().draw(item.hDC, item.rcItem, scale, scale, [&](auto &target, auto &write) {
        target.SetTransform(D2D1::Matrix3x2F::Scale(scale, scale) *
                            D2D1::Matrix3x2F::Translation(0, -top*scale));
        Surface2D s(target, write);
        s.background(w, headerHeight, c);
        const bool focused = owner_draw_button::focusVisible(item);
        if (hover || focused || (item.itemState & ODS_SELECTED))
            s.box(1, top+1, w-2, h-2, c.group, surface_style::actionCorner, focused ? c.accent : c.line);
        drawWindowGlyph(s, glyph, w/2, headerHeight/2, c.text, c.group);
    });
}

inline bool action(const DRAWITEMSTRUCT &item, const Colors &c, bool primary, bool hover = false) {
    const bool disabled = (item.itemState & ODS_DISABLED) != 0;
    const bool pressed = (item.itemState & ODS_SELECTED) != 0;
    const bool active = primary && !disabled;
    const auto fill = active ? c.accent : c.button;
    const auto ink = disabled ? c.muted : active ? c.well : c.text;
    const auto face = surface_style::actionFill(fill, pressed ? c.well : c.text, !disabled && (hover || pressed));
    return drawAction(item, c.bottom, face, active ? face : c.line, ink, active);
}

} // namespace kiki::native::ui_style::setup
