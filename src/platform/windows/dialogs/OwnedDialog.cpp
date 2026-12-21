#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "OwnedDialog.h"

#include <dwmapi.h>
#include <windowsx.h>

namespace kiki::native::owned_dialog {

bool handleFrame(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam,
                 int captionHeight, LRESULT *result) {
    switch (message) {
        case WM_NCCALCSIZE:
            /* Creation sends the wParam-FALSE form and a popup created at
             * its final size never receives the TRUE form, so both hand
             * the whole rectangle to the client; otherwise the caption
             * style would reserve a stock title bar above the painted
             * header. */
            *result = wParam ? WVR_REDRAW : 0;
            return true;
        case WM_NCHITTEST: {
            POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            ScreenToClient(dialog, &point);
            *result = point.y < captionHeight ? HTCAPTION : HTCLIENT;
            return true;
        }
        default:
            return false;
    }
}

void roundCorners(HWND dialog, int width, int height, int radius,
                  const COLORREF *borderColor) {
    if (!dialog) return;
    HRGN region = CreateRoundRectRgn(0, 0, width + 1, height + 1, radius,
                                     radius);
    if (!SetWindowRgn(dialog, region, TRUE)) DeleteObject(region);
    constexpr DWORD kWindowCornerPreference = 33;
    constexpr DWORD kRoundCorners = 2;
    constexpr DWORD kWindowBorderColor = 34;
    DwmSetWindowAttribute(dialog, kWindowCornerPreference, &kRoundCorners,
                          sizeof(kRoundCorners));
    if (borderColor)
        DwmSetWindowAttribute(dialog, kWindowBorderColor, borderColor,
                              sizeof(*borderColor));
}

void runLoop(HWND owner, HWND dialog, HWND initialFocus) {
    if (!dialog) return;
    const bool ownerWasEnabled = owner && IsWindowEnabled(owner);
    if (ownerWasEnabled) EnableWindow(owner, FALSE);
    ShowWindow(dialog, SW_SHOW);
    UpdateWindow(dialog);
    SetForegroundWindow(dialog);
    if (initialFocus) SetFocus(initialFocus);
    MSG message{};
    bool repostQuit = false;
    int quitCode = 0;
    while (IsWindow(dialog)) {
        const BOOL status = GetMessageW(&message, nullptr, 0, 0);
        if (status <= 0) {
            if (status == 0) {
                repostQuit = true;
                quitCode = static_cast<int>(message.wParam);
            }
            break;
        }
        if (!IsDialogMessageW(dialog, &message)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    if (ownerWasEnabled) {
        EnableWindow(owner, TRUE);
        SetForegroundWindow(owner);
    }
    if (repostQuit) PostQuitMessage(quitCode);
}

}  // namespace kiki::native::owned_dialog
