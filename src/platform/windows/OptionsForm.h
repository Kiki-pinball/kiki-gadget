#pragma once

#include "BufferedWindowPaint.h"
#include "SlimScrollBar.h"
#include "DpiScaling.h"
#include <algorithm>
#include <functional>
#include <string>
#include <vector>
#include <windows.h>
#include <windowsx.h>

namespace kiki::native::options_form {

// Accept only the notification from the named control. Focus, selection and
// edit notifications must never fall through to a button's action.
inline bool notification(HWND control, WPARAM command, LPARAM source, int code) {
    return control && reinterpret_cast<HWND>(source) == control &&
           LOWORD(command) == GetDlgCtrlID(control) && HIWORD(command) == code;
}

class Form {
  public:
    using ControlFactory = std::function<HWND(HWND, const wchar_t *, const wchar_t *, DWORD, int)>;
    struct Placement {
        HWND window;
        int x, y, width, height, right;
    };
    HWND window = nullptr;
    HWND owner = nullptr;
    HFONT font = nullptr;
    std::vector<Placement> controls;
    int height = 0;
    int scroll = 0;
    ControlFactory controlFactory;
    slim_scroll_bar::Bar scrollbar;
    slim_scroll_bar::Colors colors;
    int wheelRemainder = 0;

    bool create(HWND parent, HFONT textFont, ControlFactory factory = {}) {
        owner = parent;
        font = textFont;
        controlFactory = std::move(factory);
        WNDCLASSW cls{};
        cls.lpfnWndProc = procedure;
        cls.hInstance = GetModuleHandleW(nullptr);
        cls.lpszClassName = L"KikiOptionsForm";
        cls.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        RegisterClassW(&cls);
        window =
            CreateWindowExW(WS_EX_CONTROLPARENT, cls.lpszClassName, L"", WS_CHILD | WS_CLIPCHILDREN,
                            0, 0, 1, 1, parent, nullptr, cls.hInstance, this);
        return window != nullptr;
    }

    HWND add(const wchar_t *kind, const std::wstring &text, DWORD style, int id, int x, int y,
             int width, int controlHeight, int right = -1) {
        if (_wcsicmp(kind, L"BUTTON") == 0)
            style |= BS_NOTIFY;
        HWND control =
            controlFactory
                ? controlFactory(window, kind, text.c_str(), style, id)
                : CreateWindowExW(0, kind, text.c_str(), WS_CHILD | WS_VISIBLE | style, 0, 0, 1, 1,
                                  window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                  GetModuleHandleW(nullptr), nullptr);
        if (!controlFactory)
            SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        controls.push_back({control, x, y, width, controlHeight, right});
        height = std::max(height, y + (wcscmp(kind, L"COMBOBOX") == 0 ? 32 : controlHeight) + 16);
        return control;
    }

    void layout() {
        RECT client{};
        GetClientRect(window, &client);
        const UINT dpi = dpi_scaling::forWindow(window);
        const int page = dpi_scaling::logical(dpi, client.bottom);
        scrollbar.page = page;
        scrollbar.total = height + 24;
        scroll = std::clamp(scroll, 0, scrollbar.maximum());
        scrollbar.position = scroll;
        scrollbar.track = {
            client.right - dpi_scaling::pixels(dpi, 22), dpi_scaling::pixels(dpi, 12),
            client.right - dpi_scaling::pixels(dpi, 4),
            std::max(dpi_scaling::pixels(dpi, 12), static_cast<int>(client.bottom) - dpi_scaling::pixels(dpi, 12))};
        // Keep the same content inset when overflow appears, avoiding sideways jumps.
        client.right -= dpi_scaling::pixels(dpi, 22);
        // Move the entire page before painting. Reusing copied child pixels while
        // controls cross the clipped viewport leaves stale labels/fields behind.
        // SWP_NOREDRAW requires an explicit repaint of both parent and children.
        for (const auto &item : controls) {
            const int x =
                item.x >= 0 ? dpi_scaling::pixels(dpi, item.x + 12) : client.right + dpi_scaling::pixels(dpi, item.x);
            const int width = item.right >= 0 ? client.right - x - dpi_scaling::pixels(dpi, item.right)
                                              : dpi_scaling::pixels(dpi, item.width);
            SetWindowPos(item.window, nullptr, x, dpi_scaling::pixels(dpi, item.y + 12 - scroll),
                         std::max(1, width), dpi_scaling::pixels(dpi, item.height),
                         SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOREDRAW | SWP_NOCOPYBITS);
        }
        RedrawWindow(window, nullptr, nullptr,
                     RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_FRAME);
    }

    void reveal(HWND control) {
        RECT client{};
        GetClientRect(window, &client);
        const int page = dpi_scaling::logical(dpi_scaling::forWindow(window), client.bottom);
        for (const auto &item : controls)
            if (item.window == control) {
                const int bottom = item.y + 12 + std::min(item.height, 40);
                if (item.y + 12 < scroll)
                    scrollTo(item.y + 12);
                else if (bottom > scroll + page)
                    scrollTo(bottom - page);
                return;
            }
    }

  private:
    void scrollTo(int requested) {
        // The rail invalidates its own hover and capture changes. Only move
        // and repaint the page if the viewport actually changed.
        const int next = std::clamp(requested, 0, scrollbar.maximum());
        if (next == scroll) return;
        scroll = next;
        layout();
    }

    void paint(HDC dc) {
        RECT client{};
        GetClientRect(window, &client);
        HBRUSH background = CreateSolidBrush(colors.background);
        FillRect(dc, &client, background);
        DeleteObject(background);
        scrollbar.paint(dc, GetDpiForWindow(window), colors);
    }
    static LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
        auto *form = reinterpret_cast<Form *>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (message == WM_NCCREATE) {
            form = static_cast<Form *>(reinterpret_cast<CREATESTRUCTW *>(lParam)->lpCreateParams);
            form->window = window;
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(form));
        }
        if (!form)
            return DefWindowProcW(window, message, wParam, lParam);
        int next = form->scroll;
        if (form->scrollbar.pointer(window, message, lParam, &next)) {
            form->scrollTo(next);
            return 0;
        }
        switch (message) {
        case WM_PAINT:
            paintBufferedWindow(window, [&](HDC dc, const RECT &) { form->paint(dc); });
            return 0;
        case WM_PRINTCLIENT:
            form->paint(reinterpret_cast<HDC>(wParam));
            return 0;
        case WM_DPICHANGED_AFTERPARENT:
        case WM_SIZE:
            form->layout();
            return 0;
        case WM_VSCROLL: {
            switch (LOWORD(wParam)) {
            case SB_LINEUP:
                next -= 32;
                break;
            case SB_LINEDOWN:
                next += 32;
                break;
            case SB_PAGEUP:
                next -= form->scrollbar.page;
                break;
            case SB_PAGEDOWN:
                next += form->scrollbar.page;
                break;
            case SB_THUMBTRACK:
                next = HIWORD(wParam);
                break;
            default:
                return 0;
            }
            form->scrollTo(next);
            return 0;
        }
        case WM_MOUSEWHEEL:
            form->wheelRemainder += GET_WHEEL_DELTA_WPARAM(wParam);
            next -= (form->wheelRemainder / WHEEL_DELTA) * 64;
            form->wheelRemainder %= WHEEL_DELTA;
            form->scrollTo(next);
            return 0;
        case WM_COMMAND:
            if (lParam) {
                wchar_t kind[32]{};
                GetClassNameW(reinterpret_cast<HWND>(lParam), kind, 32);
                const int code = HIWORD(wParam);
                if ((wcscmp(kind, L"Edit") == 0 && code == EN_SETFOCUS) ||
                    (wcscmp(kind, L"ComboBox") == 0 && code == CBN_SETFOCUS) ||
                    (wcscmp(kind, L"Button") == 0 && code == BN_SETFOCUS))
                    form->reveal(reinterpret_cast<HWND>(lParam));
            }
            return SendMessageW(form->owner, message, wParam, lParam);
        case WM_NOTIFY:
        case WM_DRAWITEM:
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX:
        case WM_CTLCOLORBTN:
            return SendMessageW(form->owner, message, wParam, lParam);
        case WM_ERASEBKGND:
            return 1;
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }
};
} // namespace kiki::native::options_form
