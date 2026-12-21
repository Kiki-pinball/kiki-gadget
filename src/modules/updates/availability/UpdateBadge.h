#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <algorithm>
#include "../../../platform/windows/style/SemanticColors.h"

namespace kiki::native::update_availability {
inline RECT badgeRect(RECT bounds, UINT dpi) {
    const auto pixels = [dpi](int value) { return MulDiv(value, dpi, 96); };
    const int edge = static_cast<int>(std::min(bounds.right-bounds.left, bounds.bottom-bounds.top));
    const int size = std::clamp(edge/2, pixels(16), pixels(24));
    const int margin = pixels(6);
    return {bounds.right-margin-size, bounds.top+margin, bounds.right-margin, bounds.top+margin+size};
}
// Reserve a leading icon slot so availability never covers the button label.
struct ButtonContent { RECT icon, label; };
inline ButtonContent buttonContent(RECT bounds, UINT dpi) {
    const int inset = MulDiv(12,dpi,96), size = MulDiv(16,dpi,96);
    const int top = (bounds.top+bounds.bottom-size)/2;
    return {{bounds.left+inset,top,bounds.left+inset+size,top+size},
        {bounds.left+inset+size+MulDiv(8,dpi,96),bounds.top,bounds.right-inset,bounds.bottom}};
}
inline void paintDownloadIcon(HDC dc, RECT area, UINT dpi, COLORREF ink) {
    const int saved = SaveDC(dc);
    const int cx=(area.left+area.right)/2, cy=(area.top+area.bottom)/2;
    const int reach=std::max(2,static_cast<int>((area.right-area.left)/3));
    const auto pen=CreatePen(PS_SOLID,std::max(1,MulDiv(2,dpi,96)),ink);
    SelectObject(dc,pen);
    MoveToEx(dc,cx,cy-reach,nullptr); LineTo(dc,cx,cy+reach/2);
    MoveToEx(dc,cx-reach/2,cy,nullptr); LineTo(dc,cx,cy+reach/2); LineTo(dc,cx+reach/2,cy);
    MoveToEx(dc,cx-reach,cy+reach/2,nullptr); LineTo(dc,cx-reach,cy+reach);
    LineTo(dc,cx+reach,cy+reach); LineTo(dc,cx+reach,cy+reach/2);
    RestoreDC(dc,saved); DeleteObject(pen);
}
inline void paintBadge(HDC dc, RECT bounds, UINT dpi, COLORREF accent, bool contrast) {
    const auto area=badgeRect(bounds,dpi);
    const int saved=SaveDC(dc);
    const auto brush=CreateSolidBrush(contrast ? GetSysColor(COLOR_HIGHLIGHT) : accent);
    SelectObject(dc,brush); SelectObject(dc,GetStockObject(NULL_PEN));
    Ellipse(dc,area.left,area.top,area.right,area.bottom);
    RECT icon=area; InflateRect(&icon,-MulDiv(4,dpi,96),-MulDiv(4,dpi,96));
    paintDownloadIcon(dc,icon,dpi,contrast ? GetSysColor(COLOR_HIGHLIGHTTEXT) : ui_style::color::primaryText);
    RestoreDC(dc,saved); DeleteObject(brush);
}
inline void paintStatusDot(HDC dc, RECT bounds, UINT dpi, COLORREF accent, bool contrast) {
    const int saved=SaveDC(dc), size=MulDiv(7,dpi,96), inset=MulDiv(6,dpi,96);
    const auto brush=CreateSolidBrush(contrast ? GetSysColor(COLOR_HIGHLIGHT) : accent);
    SelectObject(dc,brush); SelectObject(dc,GetStockObject(NULL_PEN));
    Ellipse(dc,bounds.right-inset-size,bounds.top+inset,bounds.right-inset,bounds.top+inset+size);
    RestoreDC(dc,saved); DeleteObject(brush);
}
inline void paintUpdateButton(HDC dc, RECT bounds, UINT dpi, HFONT font, COLORREF accent,
    bool contrast, bool pressed, bool focused, COLORREF text = ui_style::color::primaryText) {
    const int saved = SaveDC(dc);
    const auto ink = contrast ? GetSysColor(COLOR_HIGHLIGHTTEXT) : text;
    const auto fill = contrast ? GetSysColor(COLOR_HIGHLIGHT) : accent;
    const auto brush = CreateSolidBrush(fill);
    SelectObject(dc, brush); SelectObject(dc, GetStockObject(NULL_PEN));
    const int radius = MulDiv(10, dpi, 96);
    RoundRect(dc, bounds.left+1, bounds.top+1, bounds.right-1, bounds.bottom-1, radius, radius);
    SelectObject(dc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
    SetBkMode(dc, TRANSPARENT); SetTextColor(dc, ink);
    if (pressed) OffsetRect(&bounds, 1, 1);
    DrawTextW(dc, L"Update", -1, &bounds, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    if (focused) { const int inset = MulDiv(3,dpi,96); InflateRect(&bounds, -inset, -inset); DrawFocusRect(dc, &bounds); }
    RestoreDC(dc, saved); DeleteObject(brush);
}
} // namespace kiki::native::update_availability
