#pragma once

#include "Style.h"

namespace kiki::native::ui_style {

// One GDI surface primitive for buttons, choice cards and progress indicators.
// Radius and bounds are already in device pixels; color roles come from Palette.
inline void fillSurface(HDC dc, const RECT &bounds, COLORREF fill, COLORREF edge,
                        int radius, bool circular = false) {
    HBRUSH brush = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, field::border, edge);
    const auto oldBrush = SelectObject(dc, brush);
    const auto oldPen = SelectObject(dc, pen);
    if (circular)
        Ellipse(dc, bounds.left, bounds.top, bounds.right, bounds.bottom);
    else
        RoundRect(dc, bounds.left, bounds.top, bounds.right, bounds.bottom, radius, radius);
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
    DeleteObject(pen);
    DeleteObject(brush);
}

} // namespace kiki::native::ui_style
