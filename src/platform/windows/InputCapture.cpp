#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "modules/workspace/shell/DialogChrome.h"
#include "DpiScaling.h"
#include "InputMonitor.h"

namespace kiki::native::bindings {
namespace {
constexpr int Instructions = 101;
constexpr int Close = 102;
constexpr wchar_t Title[] = L"Assign binding";

struct CaptureView {
    tool_chrome::ThemeBrushes brushes;
    bool gamepad;
};

void layoutCapture(HWND window) {
    RECT client{};
    GetClientRect(window, &client);
    dialog_chrome::layoutCaption(window, {Close});
    const auto dpi = dpi_scaling::forWindow(window);
    const int inset = dpi_scaling::pixels(dpi, ui_style::surface_style::margin);
    const int top = dpi_scaling::pixels(dpi, dialog_chrome::headerHeight + ui_style::space::medium);
    dialog_chrome::layoutActions(window, {{IDCANCEL, 112}});
    MoveWindow(GetDlgItem(window, Instructions), inset, top, client.right - 2*inset,
               client.bottom - top - dpi_scaling::pixels(dpi, 70), TRUE);
}

LRESULT CALLBACK captureProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        const auto *create = reinterpret_cast<CREATESTRUCTW *>(lParam);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    }
    auto *view = reinterpret_cast<CaptureView *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (!view) return DefWindowProcW(window, message, wParam, lParam);
    LRESULT result{};
    if (dialog_chrome::handleFrame(window, message, wParam, lParam, view->brushes,
                                   {0, Close}, &result)) {
        if (message == WM_DPICHANGED) layoutCapture(window);
        return result;
    }
    if (message == WM_PAINT) {
        tool_chrome::paintBuffered(window, [&](HDC dc, const RECT &client) {
            dialog_chrome::paintHeader(window, dc, client, view->brushes.theme(), Title,
                view->gamepad ? L"Waiting for a controller button" : L"Waiting for a key combination");
        });
        return 0;
    }
    if (message == WM_COMMAND && (LOWORD(wParam) == IDCANCEL || LOWORD(wParam) == Close)) {
        DestroyWindow(window);
        return 0;
    }
    if (message == WM_KEYDOWN && wParam == VK_ESCAPE) {
        DestroyWindow(window);
        return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}
}

bool capture(HWND owner, bool gamepad, std::wstring *binding) {
    if (!binding || capturing()) return false;
    WNDCLASSW cls{};
    cls.lpfnWndProc = captureProcedure;
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpszClassName = L"KikiInputCapture";
    cls.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    if (!RegisterClassW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
    CaptureView view{tool_chrome::ThemeBrushes(ui_style::surface_style::dialog::theme(tool_chrome::rememberedTheme(owner))), gamepad};
    HWND window = tool_chrome::createOwnedWindow(cls.hInstance, owner, cls.lpszClassName,
        Title, 516, 222, &view, tool_chrome::OwnedWindowKind::Dialog);
    if (!window) return false;
    tool_chrome::applyFrame(window, view.brushes.theme());
    const wchar_t *message = gamepad
        ? L"Release any held buttons, then press the button to assign.\r\nGadget shortcuts are paused. Press Esc to cancel."
        : L"Hold any modifiers, then press the key to assign.\r\nGadget shortcuts are paused. Press Esc to cancel.";
    tool_chrome::addChild(window, cls.hInstance, L"STATIC", message, SS_NOPREFIX, Instructions);
    tool_chrome::addChild(window, cls.hInstance, L"BUTTON", L"Close", WS_TABSTOP, Close);
    tool_chrome::addChild(window, cls.hInstance, L"BUTTON", L"Cancel", WS_TABSTOP, IDCANCEL);
    dialog_chrome::watchButtons(window);
    layoutCapture(window);
    bool accepted = false;
    captureConsumer = [&](Input input) {
        if (!IsWindow(window)) return;
        if (input.kind == L'K' && input.code == VK_ESCAPE) { DestroyWindow(window); return; }
        if ((input.kind == L'J') != gamepad) return;
        *binding = encode(input);
        accepted = true;
        DestroyWindow(window);
    };
    const bool wasEnabled = IsWindowEnabled(owner) != FALSE;
    EnableWindow(owner, FALSE);
    ShowWindow(window, SW_SHOW);
    SetForegroundWindow(window);
    MSG event{};
    while (IsWindow(window)) {
        const BOOL received = GetMessageW(&event, nullptr, 0, 0);
        if (received <= 0) { if (!received) PostQuitMessage(static_cast<int>(event.wParam)); break; }
        if (!IsDialogMessageW(window, &event)) { TranslateMessage(&event); DispatchMessageW(&event); }
    }
    captureConsumer = {};
    if (IsWindow(window)) DestroyWindow(window);
    if (wasEnabled) EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);
    return accepted;
}
} // namespace kiki::native::bindings
