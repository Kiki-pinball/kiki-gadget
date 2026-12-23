#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <algorithm>
#include "../../../platform/windows/style/SemanticColors.h"

namespace kiki::native::update_availability {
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
inline void paintStatusDot(HDC dc, RECT bounds, UINT dpi, COLORREF accent, bool contrast) {
    const int saved=SaveDC(dc), size=MulDiv(7,dpi,96), inset=MulDiv(6,dpi,96);
    const auto brush=CreateSolidBrush(contrast ? GetSysColor(COLOR_HIGHLIGHT) : accent);
    SelectObject(dc,brush); SelectObject(dc,GetStockObject(NULL_PEN));
    Ellipse(dc,bounds.right-inset-size,bounds.top+inset,bounds.right-inset,bounds.top+inset+size);
    RestoreDC(dc,saved); DeleteObject(brush);
}
} // namespace kiki::native::update_availability
