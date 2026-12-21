#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "KikiGadgetOperations.h"
#include "modules/runtime/launch/RomLaunch.h"
#include "modules/workspace/shell/DialogChrome.h"

#include <vector>

namespace kiki::gadget_app {
namespace {

namespace tool_chrome = kiki::native::tool_chrome;

constexpr wchar_t kRuntimeOptionsClass[] = L"KikiGadgetRuntimeOptions";
constexpr int kRuntimeOptionsClose = 7101;
constexpr int kRuntimeOptionsEdit = 7102;
constexpr int kRuntimeOptionsWidth = 560;
constexpr int kRuntimeOptionsHeight = 420;
constexpr tool_chrome::HeaderButtons kRuntimeOptionsButtons{
    0, kRuntimeOptionsClose, 0, IDOK};

struct RuntimeOptionsContext {
    AppState *state = nullptr;
    HWND edit = nullptr;
    tool_chrome::ThemeBrushes brushes;
};

void layoutRuntimeOptions(HWND window) {
    const auto px = [window](int logical) {
        return tool_chrome::scaled(window, logical);
    };
    RECT client{};
    GetClientRect(window, &client);
    const HWND field = GetDlgItem(window, kRuntimeOptionsEdit);
    native::dialog_chrome::layoutCaption(window, {kRuntimeOptionsClose});
    const int pad = px(native::dialog_chrome::inset);
    const int top = px(native::dialog_chrome::headerHeight + native::ui_style::space::medium);
    MoveWindow(field, pad, top, client.right - 2*pad,
               client.bottom - top - px(native::dialog_chrome::footer + 54), TRUE);
    tool_chrome::roundChildWindow(field, 2 * native::ui_style::surface_style::actionCorner);
    native::dialog_chrome::layoutActions(window, {{IDCANCEL, 100}, {IDOK, 132}});
}

void createRuntimeOptionsControls(HWND window,
                                  RuntimeOptionsContext *context) {
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    tool_chrome::addChild(window, instance, L"BUTTON", L"Close", BS_PUSHBUTTON,
                          kRuntimeOptionsClose);
    context->edit = tool_chrome::addChild(
        window, instance, L"EDIT",
        context->state->workbench.runtimeOptions.c_str(),
        WS_TABSTOP | WS_VSCROLL | ES_LEFT | ES_MULTILINE | ES_AUTOVSCROLL |
            ES_WANTRETURN,
        kRuntimeOptionsEdit);
    tool_chrome::addChild(window, instance, L"BUTTON", L"Cancel", BS_PUSHBUTTON | WS_TABSTOP, IDCANCEL);
    tool_chrome::addChild(window, instance, L"BUTTON", L"Save options", BS_DEFPUSHBUTTON | WS_TABSTOP, IDOK);
    native::dialog_chrome::watchButtons(window);
    layoutRuntimeOptions(window);
}

void saveRuntimeOptions(HWND window, RuntimeOptionsContext *context) {
    AppState *state = context->state;
    const int length = GetWindowTextLengthW(context->edit);
    std::vector<wchar_t> buffer(static_cast<size_t>(length) + 1u);
    GetWindowTextW(context->edit, buffer.data(), length + 1);
    std::wstring text(buffer.data());
    for (const auto option : {
             kiki::native::workbench::RuntimeToggle::InsiderConnected,
             kiki::native::workbench::RuntimeToggle::Topper,
             kiki::native::workbench::RuntimeToggle::FactoryConfigInvalid,
             kiki::native::workbench::RuntimeToggle::QrReaderDisconnected})
        text = kiki::native::rom_launch::removeRuntimeOption(text, option);
    setControlText(state->window, IdSimpleRuntimeOptions, text);
    state->workbench.runtimeOptions = text;
    state->settings.runtimeOptions = text;
    kiki::native::workbench::saveSettings(state->paths, state->workbench,
                                          nullptr);
    DestroyWindow(window);
}

void paintRuntimeOptions(HWND window, HDC device, const RECT &client,
                         const RuntimeOptionsContext *context) {
    const auto &theme = context->brushes.theme();
    native::dialog_chrome::paintHeader(window, device, client, theme, L"Runtime options",
        L"Enter one environment variable per line as NAME or NAME=value.");
    native::dialog_chrome::frameField(window, device, kRuntimeOptionsEdit, theme);
    const auto dpi = native::dpi_scaling::forWindow(window);
    const auto pad = native::dpi_scaling::pixels(dpi, native::dialog_chrome::inset);
    const LONG bottom = client.bottom - native::dpi_scaling::pixels(dpi, native::dialog_chrome::footer);
    native::ui_style::drawLabel(device, {pad, bottom - native::dpi_scaling::pixels(dpi, 54),
        client.right-pad, bottom}, dpi, L"Changes apply the next time you start a game.",
        theme.background, theme.muted, native::ui_style::surface_style::secondary);
}

LRESULT CALLBACK runtimeOptionsProcedure(HWND window, UINT message,
                                         WPARAM wParam, LPARAM lParam) {
    auto *context = reinterpret_cast<RuntimeOptionsContext *>(
        GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto *create = reinterpret_cast<const CREATESTRUCTW *>(lParam);
        SetWindowLongPtrW(window, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        return TRUE;
    }
    if (!context) return DefWindowProcW(window, message, wParam, lParam);
    LRESULT result = 0;
    if (native::dialog_chrome::handleFrame(window, message, wParam, lParam,
                                            context->brushes,
                                            kRuntimeOptionsButtons, &result)) {
        if (message == WM_DPICHANGED) layoutRuntimeOptions(window);
        return result;
    }
    switch (message) {
        case WM_CREATE:
            tool_chrome::applyFrame(window, context->brushes.theme());
            createRuntimeOptionsControls(window, context);
            return 0;
        case WM_PAINT:
            tool_chrome::paintBuffered(
                window, [window, context](HDC device, const RECT &client) {
                    paintRuntimeOptions(window, device, client, context);
                });
            return 0;
        case WM_COMMAND:
            if (LOWORD(wParam) == IDOK) {
                saveRuntimeOptions(window, context);
                return 0;
            }
            if (LOWORD(wParam) == IDCANCEL ||
                LOWORD(wParam) == kRuntimeOptionsClose) {
                DestroyWindow(window);
                return 0;
            }
            break;
        case WM_CLOSE:
            DestroyWindow(window);
            return 0;
        case WM_DESTROY:
            SetWindowLongPtrW(window, GWLP_USERDATA, 0);
            delete context;
            return 0;
        default:
            break;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

}  // namespace

void showRuntimeOptionsWindow(AppState *state) {
    if (!state || !state->window) return;
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = runtimeOptionsProcedure;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.hbrBackground = nullptr;
    windowClass.lpszClassName = kRuntimeOptionsClass;
    if (!RegisterClassExW(&windowClass) &&
        GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return;
    auto *context = new RuntimeOptionsContext;
    context->state = state;
    context->brushes.updateDialog(state->workbench.launchpadPalette);
    HWND window = tool_chrome::createOwnedWindow(
        GetModuleHandleW(nullptr), state->window, kRuntimeOptionsClass,
        L"Runtime options", kRuntimeOptionsWidth, kRuntimeOptionsHeight,
        context, tool_chrome::OwnedWindowKind::Dialog);
    if (!window) {
        delete context;
        return;
    }
    kiki::native::owned_dialog::runLoop(state->window, window,
                                        context->edit);
}

}  // namespace kiki::gadget_app
