#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "ToolWindowChrome.h"
#include "ThemedListBox.h"
#include "platform/windows/dialogs/TextInputStyle.h"

#include <commctrl.h>
#include <dwmapi.h>
#include <windowsx.h>

#include <algorithm>

/* Frame-level chrome: window creation, DWM frame attributes, the pin state,
 * header icon placement, and hit testing. Control painting lives in
 * ToolWindowChrome.cpp. */
namespace kiki::native::tool_chrome {

HWND createTopLevelWindow(HINSTANCE instance, const wchar_t *className,
                          const wchar_t *title, int width, int height,
                          void *createParameter, bool initiallyPinned) {
    HWND window = CreateWindowExW(
        topLevelExtendedStyle(initiallyPinned), className, title,
        custom_window_chrome::kResizableWindowStyle,
        CW_USEDEFAULT, CW_USEDEFAULT, width, height, nullptr, nullptr,
        instance, createParameter);
    if (window) custom_window_chrome::setNativeTitle(window, title);
    return window;
}

HWND createOwnedWindow(HINSTANCE instance, HWND owner,
                       const wchar_t *className, const wchar_t *title,
                       int logicalWidth, int logicalHeight,
                       void *createParameter, OwnedWindowKind kind) {
    const UINT dpi = dpi_scaling::forWindow(owner);
    const int width = dpi_scaling::pixels(dpi, logicalWidth);
    const int height = dpi_scaling::pixels(dpi, logicalHeight);
    const POINT origin =
        custom_window_chrome::centeredOverOwner(owner, width, height);
    HWND window = CreateWindowExW(
        ownedWindowExtendedStyle(kind), className, title,
        ownedWindowStyle(kind), origin.x, origin.y, width, height, owner,
        nullptr, instance, createParameter);
    if (window) custom_window_chrome::setNativeTitle(window, title);
    return window;
}

int scaled(HWND window, int logical) {
    return dpi_scaling::scaled(window, logical);
}

int headerHeight(HWND window) {
    return scaled(window, kHeaderHeight);
}

void applyFrame(HWND window, const tool_theme::Theme &theme) {
    if (!window) return;
    constexpr DWORD kImmersiveDarkMode = 20;
    constexpr DWORD kWindowCornerPreference = 33;
    constexpr DWORD kRoundCorners = 2;
    constexpr DWORD kWindowBorderColor = 34;
    BOOL dark = TRUE;
    DwmSetWindowAttribute(window, kImmersiveDarkMode, &dark, sizeof(dark));
    DwmSetWindowAttribute(window, kWindowCornerPreference, &kRoundCorners,
                          sizeof(kRoundCorners));
    DwmSetWindowAttribute(window, kWindowBorderColor, &theme.accent,
                          sizeof(theme.accent));
    // Controls made after this take the theme from addChild; the ones
    // already there (a palette change) are re-themed here.
    rememberTheme(window, theme);
    EnumChildWindows(window, [](HWND child, LPARAM data) -> BOOL {
        const auto &current = *reinterpret_cast<const tool_theme::Theme *>(data);
        wchar_t className[32]{};
        GetClassNameW(child, className, 32);
        if (_wcsicmp(className, L"EDIT") == 0) {
            text_input_style::setTheme(child, current);
            RedrawWindow(child, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME);
        } else if (_wcsicmp(className, L"LISTBOX") == 0) {
            themed_list_box::setTheme(child, current);
            InvalidateRect(child, nullptr, TRUE);
        } else if (_wcsicmp(className, WC_COMBOBOXW) == 0) {
            applyComboTheme(child, current);
        } else if (_wcsicmp(className, L"BUTTON") == 0) {
            const DWORD buttonType = static_cast<DWORD>(GetWindowLongPtrW(child, GWL_STYLE)) & BS_TYPEMASK;
            if (buttonType == BS_CHECKBOX || buttonType == BS_AUTOCHECKBOX ||
                buttonType == BS_3STATE || buttonType == BS_AUTO3STATE)
                applyCheckBoxTheme(child, current);
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&theme));
}

void addAlwaysOnTopMenuItem(HWND window) {
    HMENU menu = GetSystemMenu(window, FALSE);
    if (!menu) return;
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (pinned(window) ? MF_CHECKED : MF_UNCHECKED),
                kAlwaysOnTopCommand, L"Always on top");
}

bool pinned(HWND window) {
    return window &&
           (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
}

void setPinned(HWND window, bool pinned) {
    if (!window) return;
    SetWindowPos(window, pinned ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    syncAlwaysOnTopMenuItem(window);
}

void syncAlwaysOnTopMenuItem(HWND window) {
    if (HMENU menu = window ? GetSystemMenu(window, FALSE) : nullptr)
        CheckMenuItem(menu, kAlwaysOnTopCommand,
                      MF_BYCOMMAND |
                          (pinned(window) ? MF_CHECKED : MF_UNCHECKED));
}

int layoutHeaderIcons(HWND window, const RECT &client,
                      const int *idsLeftToRight, std::size_t count) {
    const int margin = scaled(window, kHeaderMargin);
    const int gap = scaled(window, kHeaderGap);
    const int icon = scaled(window, kHeaderIconSize);
    const int top = scaled(window, kHeaderIconTop);
    int left = static_cast<int>(client.right) - margin;
    for (std::size_t index = count; index > 0; --index) {
        left = std::max(margin, left - icon);
        MoveWindow(GetDlgItem(window, idsLeftToRight[index - 1]), left, top,
                   icon, icon, TRUE);
        left -= gap;
    }
    return count ? left + gap : static_cast<int>(client.right) - margin;
}

int layoutHeaderIcons(HWND window, const RECT &client, int pinId,
                      int closeId) {
    const int ids[] = {pinId, closeId};
    return layoutHeaderIcons(window, client, ids, 2);
}

LRESULT hitTest(HWND window, LPARAM lParam, const int *headerControlIds,
                std::size_t headerControlCount, const FramePolicy &policy) {
    POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
    ScreenToClient(window, &point);
    RECT client{};
    GetClientRect(window, &client);
    const LRESULT hit = classifyFramePoint(
        point, client, scaled(window, kResizeBorder),
        scaled(window, policy.captionHeight), policy.resizable);
    if (hit != HTCAPTION) return hit;
    for (std::size_t index = 0; index < headerControlCount; ++index) {
        HWND control = GetDlgItem(window, headerControlIds[index]);
        if (!control) continue;
        RECT bounds{};
        GetWindowRect(control, &bounds);
        MapWindowPoints(nullptr, window, reinterpret_cast<POINT *>(&bounds),
                        2);
        if (PtInRect(&bounds, point)) return HTCLIENT;
    }
    return HTCAPTION;
}

bool handleOwnedDialogFrame(HWND window, UINT message, WPARAM wParam,
                            LPARAM lParam, const ThemeBrushes &brushes,
                            const HeaderButtons &buttons, LRESULT *result) {
    switch (message) {
        case WM_NCCALCSIZE:
            /* Creation sends the wParam-FALSE form, and a popup created at
             * its final size never receives the TRUE form, so both must
             * hand the whole window rectangle to the client. Leaving the
             * FALSE form to DefWindowProc reserved a stock title bar above
             * the tool header and shortened the body. The TRUE form asks
             * for a full repaint: the header buttons sit at the right edge,
             * and the old client bits the system copies on a resize would
             * otherwise keep their previous images. */
            *result = wParam ? WVR_REDRAW : 0;
            return true;
        case WM_NCHITTEST: {
            int headerControls[2] = {};
            std::size_t count = 0;
            for (int id : {buttons.minimize, buttons.close})
                if (id) headerControls[count++] = id;
            *result = hitTest(window, lParam, headerControls, count,
                              kFixedFrame);
            return true;
        }
        case WM_ERASEBKGND:
            *result = 1;
            return true;
        case WM_DPICHANGED: {
            dpi_scaling::applySuggestedBounds(window, lParam);
            refreshChildFonts(window);
            InvalidateRect(window, nullptr, FALSE);
            *result = 0;
            return true;
        }
        case WM_DRAWITEM:
            drawStandardButton(
                reinterpret_cast<const DRAWITEMSTRUCT *>(lParam),
                brushes.theme(), buttons);
            *result = TRUE;
            return true;
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX:
            *result = colorChild(message, wParam, lParam, brushes.theme(),
                                 brushes.background(), brushes.panel());
            return true;
    }
    return false;
}

}  // namespace kiki::native::tool_chrome
