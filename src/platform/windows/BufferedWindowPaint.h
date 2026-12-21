#pragma once

#include <windows.h>
#include <algorithm>

namespace kiki::native {

// Present the complete client surface at once, retaining the update-region clip.
template <typename Paint>
void paintBufferedWindow(HWND window, const Paint &paint) {
    PAINTSTRUCT paintState{};
    HDC device = BeginPaint(window, &paintState);
    RECT client{};
    GetClientRect(window, &client);
    HDC buffer = CreateCompatibleDC(device);
    HBITMAP bitmap = CreateCompatibleBitmap(
        device, std::max<LONG>(1, client.right),
        std::max<LONG>(1, client.bottom));
    HGDIOBJ previous = buffer && bitmap
        ? SelectObject(buffer, bitmap) : nullptr;
    HDC target = buffer && bitmap ? buffer : device;
    paint(target, client);
    if (buffer && bitmap)
        BitBlt(device, 0, 0, client.right, client.bottom, buffer, 0, 0,
               SRCCOPY);
    if (previous) SelectObject(buffer, previous);
    if (bitmap) DeleteObject(bitmap);
    if (buffer) DeleteDC(buffer);
    EndPaint(window, &paintState);
}

} // namespace kiki::native
