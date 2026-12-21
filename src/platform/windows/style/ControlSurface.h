#pragma once

#include "Surface2D.h"
#include "Surface.h"
#include "../OwnerDrawButton.h"
#include <algorithm>

namespace kiki::native::ui_style {

// A buffered control owns its entire rectangle. Use row-local DIPs even when
// the owner draws many rows into the same DC at nonzero offsets.
inline DcRenderer &controlRenderer() {
    static thread_local DcRenderer renderer;
    return renderer;
}

template<class Paint>
bool drawControl(HDC dc, RECT bounds, UINT dpi, COLORREF background, Paint paint) {
    const float scale = dpi ? dpi / 96.f : 1.f;
    return controlRenderer().draw(dc, bounds, scale, scale, [&](auto &target, auto &write) {
        target.SetTransform(D2D1::Matrix3x2F::Scale(scale, scale));
        Surface2D surface(target, write);
        surface.clear(background);
        paint(surface, (bounds.right - bounds.left) / scale, (bounds.bottom - bounds.top) / scale);
    });
}

// Diameter is in device pixels, matching the Win32 artwork clip region.
inline void drawPanel(HDC dc, RECT bounds, UINT dpi, COLORREF background, COLORREF fill,
                      COLORREF edge, int diameter, int thickness = 1) {
    const float scale = dpi / 96.f;
    if (drawControl(dc, bounds, dpi, background, [&](auto &s, float w, float h) {
        const float r = diameter / (2*scale), inset = thickness / scale;
        s.box(0, 0, w, h, edge, r);
        s.box(inset, inset, w-2*inset, h-2*inset, fill, std::max(0.f, r-inset));
    })) return;
    fillSurface(dc, bounds, fill, edge, diameter);
}

inline void toolPanel(HWND window, HDC dc, RECT bounds, const tool_theme::Theme &theme,
                      COLORREF fill, COLORREF edge = CLR_INVALID) {
    const UINT dpi = GetDpiForWindow(window);
    drawPanel(dc, bounds, dpi, theme.background, fill, edge == CLR_INVALID ? theme.edge : edge,
              MulDiv(2 * surface_style::actionCorner, dpi, 96));
}

enum class WindowGlyph { Close, Minimize, Maximize, Restore, Pin, Pinned };

inline void drawWindowGlyph(Surface2D &s, WindowGlyph glyph, float x, float y,
                            COLORREF ink, COLORREF fill) {
    if (glyph == WindowGlyph::Close) {
        s.line(x-5, y-5, x+5, y+5, ink);
        s.line(x+5, y-5, x-5, y+5, ink);
    } else if (glyph == WindowGlyph::Pin || glyph == WindowGlyph::Pinned) {
        const bool pinned = glyph == WindowGlyph::Pinned;
        const auto line = [&](float a, float b, float c, float d) {
            const float z = .70710678f;
            if (pinned) s.line(x+a, y+b, x+c, y+d, ink);
            else s.line(x+(a-b)*z, y+(a+b)*z, x+(c-d)*z, y+(c+d)*z, ink);
        };
        line(-4, -7, 4, -7);
        for (int side : {-1, 1}) {
            line(3*side, -7, 3*side, -1);
            line(3*side, -1, 6*side, 2);
        }
        line(-6, 2, 6, 2);
        line(0, 2, 0, 8);
    } else if (glyph == WindowGlyph::Minimize) {
        s.line(x-6, y, x+6, y, ink);
    } else {
        const bool restore = glyph == WindowGlyph::Restore;
        if (restore) s.box(x-3, y-7, 10, 10, fill, 1, ink);
        s.box(x-5-(restore ? 2 : 0), y-5+(restore ? 2 : 0), 10, 10, fill, 1, ink);
    }
}

inline bool drawAction(const DRAWITEMSTRUCT &item, COLORREF background, COLORREF fill,
                       COLORREF edge, COLORREF ink, bool primary, bool circular = false) {
    wchar_t label[256]{};
    GetWindowTextW(item.hwndItem, label, 256);
    const UINT dpi = GetDpiForWindow(item.hwndItem);
    if (!drawControl(item.hDC, item.rcItem, dpi, background, [&](auto &s, float w, float h) {
        const float corner = circular ? std::min(w, h) / 2 : surface_style::actionCorner;
        s.box(.5f, .5f, w-1, h-1, fill, corner, edge);
        s.text(w/2, h/2, label, surface_style::secondary, ink, primary,
               DWRITE_TEXT_ALIGNMENT_CENTER, w-8, 11);
    })) return false;
    if (owner_draw_button::focusVisible(item)) {
        RECT focus = item.rcItem;
        const int inset = MulDiv(button::focusInset, dpi, 96);
        InflateRect(&focus, -inset, -inset);
        DrawFocusRect(item.hDC, &focus);
    }
    return true;
}

// For opaque single-line rows only. Keep artwork and transparent labels intact.
inline void drawLabel(HDC dc, RECT bounds, UINT dpi, std::wstring_view text,
                      COLORREF background, COLORREF ink, float size, bool emphasis = false,
                      DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING) {
    if (drawControl(dc, bounds, dpi, background, [&](auto &s, float w, float h) {
        const float x = align == DWRITE_TEXT_ALIGNMENT_CENTER ? w/2 :
                        align == DWRITE_TEXT_ALIGNMENT_TRAILING ? w : 0;
        s.text(x, h/2, text, size, ink, emphasis, align, w);
    })) return;
    const int saved = SaveDC(dc);
    SetTextColor(dc, ink);
    SetBkMode(dc, TRANSPARENT);
    const UINT flags = align == DWRITE_TEXT_ALIGNMENT_CENTER ? DT_CENTER :
                       align == DWRITE_TEXT_ALIGNMENT_TRAILING ? DT_RIGHT : DT_LEFT;
    DrawTextW(dc, text.data(), static_cast<int>(text.size()), &bounds,
              flags | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    RestoreDC(dc, saved);
}

}  // namespace kiki::native::ui_style
