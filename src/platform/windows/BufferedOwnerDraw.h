#pragma once
#include <windows.h>

namespace kiki::native {
// Commit a complete owner-drawn frame at once, preserving the caller's clip.
template <typename Paint>
void drawBufferedItem(const DRAWITEMSTRUCT *item, Paint paint) {
    const auto &area = item->rcItem;
    const int width = area.right - area.left, height = area.bottom - area.top;
    if (width <= 0 || height <= 0) return;
    HDC buffer = CreateCompatibleDC(item->hDC);
    HBITMAP bitmap = CreateCompatibleBitmap(item->hDC, width, height);
    if (!buffer || !bitmap) {
        if (bitmap) DeleteObject(bitmap);
        if (buffer) DeleteDC(buffer);
        paint(item);
        return;
    }
    const auto previous = SelectObject(buffer, bitmap);
    // Compatible DCs start with the stock font, not the control's DPI-scaled
    // font selected by BUTTON for WM_DRAWITEM.
    const auto previousFont = SelectObject(buffer, GetCurrentObject(item->hDC, OBJ_FONT));
    SetWindowOrgEx(buffer, area.left, area.top, nullptr);
    BitBlt(buffer, area.left, area.top, width, height, item->hDC, area.left, area.top, SRCCOPY);
    DRAWITEMSTRUCT frame = *item;
    frame.hDC = buffer;
    paint(&frame);
    BitBlt(item->hDC, area.left, area.top, width, height, buffer, area.left, area.top, SRCCOPY);
    SelectObject(buffer, previousFont);
    SelectObject(buffer, previous);
    DeleteObject(bitmap);
    DeleteDC(buffer);
}
} // namespace kiki::native
