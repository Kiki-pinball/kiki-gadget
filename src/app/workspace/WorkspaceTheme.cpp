#include "WorkspaceWindowOperations.h"

namespace kiki::native::workspace {

ToolTheme toolTheme(const Context *context) {
    return tool_theme::forPalette(context && context->owner->settings
        ? context->owner->settings->launchpadPalette : L"purple");
}

DialogTheme dialogTheme(const Context *context) {
    return tool_theme::dialogForPalette(context && context->owner->settings
        ? context->owner->settings->launchpadPalette : L"purple");
}

COLORREF mixColor(COLORREF first, COLORREF second, int firstWeight) {
    return tool_theme::blendColor(second, first, firstWeight, 100);
}

void refreshThemeBrushes(Context *context) {
    if (!context) return;
    if (context->background) DeleteObject(context->background);
    if (context->edit) DeleteObject(context->edit);
    const ToolTheme theme = toolTheme(context);
    context->background = CreateSolidBrush(theme.background);
    context->edit = CreateSolidBrush(theme.panel);
    if (!context->window) return;
    for (int id : {IdSwitchList, IdDeviceList})
        tool_chrome::applyListTheme(GetDlgItem(context->window, id), theme);
    /* Every combo in a workspace window gets the shared face, not a named
     * list: the Playtests scope combo was missing from the list and kept
     * the stock look beside the themed ones. */
    struct ComboPass { ToolTheme theme; };
    ComboPass pass{theme};
    EnumChildWindows(context->window, [](HWND child, LPARAM data) -> BOOL {
        wchar_t className[32]{};
        GetClassNameW(child, className, 32);
        if (_wcsicmp(className, WC_COMBOBOXW) == 0)
            tool_chrome::applyComboTheme(child, reinterpret_cast<ComboPass *>(data)->theme);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&pass));
}

bool setTextIfChanged(HWND control, const wchar_t *text) {
    return tool_chrome::setTextIfChanged(control, text);
}

std::wstring sessionClockText(const Windows::Impl *owner) {
    SYSTEMTIME local{};
    GetLocalTime(&local);
    using session_status::ActiveFrontend;
    ActiveFrontend activeFrontend = ActiveFrontend::None;
    std::uint64_t elapsedSeconds = 0;
    if (owner && owner->runtime && owner->runtime->running() &&
        owner->runtimeSessionStartedAt) {
        activeFrontend = ActiveFrontend::Rom;
        elapsedSeconds =
            (GetTickCount64() - owner->runtimeSessionStartedAt) / 1000;
    } else if (owner && owner->remoteSession &&
               owner->remoteSession->running()) {
        activeFrontend = ActiveFrontend::Vpx;
    }
    return session_status::formatWallClockAndActiveFrontendOffset(
        local.wHour, local.wMinute, local.wSecond, activeFrontend,
        elapsedSeconds);
}

void setEnabledIfChanged(HWND control, bool enabled) {
    if (control && (IsWindowEnabled(control) != FALSE) != enabled)
        EnableWindow(control, enabled ? TRUE : FALSE);
}

HWND addChild(Context *context, const wchar_t *kind, const wchar_t *text,
              DWORD style, int id) {
    return tool_chrome::addChild(context->window, context->owner->instance,
                                 kind, text, style, id);
}

HWND addControlTooltip(HWND owner, HWND target, const wchar_t *text) {
    HWND tooltip = CreateWindowExW(
        WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
        WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
        CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
        owner, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!tooltip) return nullptr;
    TOOLINFOW info{};
    info.cbSize = sizeof(info);
    info.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
    info.hwnd = owner;
    info.uId = reinterpret_cast<UINT_PTR>(target);
    info.lpszText = const_cast<wchar_t *>(text);
    SendMessageW(tooltip, TTM_ADDTOOLW, 0,
                 reinterpret_cast<LPARAM>(&info));
    SendMessageW(tooltip, TTM_SETMAXTIPWIDTH, 0, 460);
    return tooltip;
}

HWND addFpsOverlayTooltip(Context *context) {
    HWND tooltip = CreateWindowExW(
        WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
        WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
        CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
        context->window, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!tooltip) return nullptr;
    TOOLINFOW info{};
    info.cbSize = sizeof(info);
    info.uFlags = TTF_SUBCLASS;
    info.hwnd = context->window;
    info.uId = 1;
    info.rect = {scaled(context->window, 12), scaled(context->window, 12),
                 scaled(context->window, 290), scaled(context->window, 64)};
    info.lpszText = const_cast<wchar_t *>(
        L"FPS pipeline: SRC is game/runtime frame publication; HOST is frames "
        L"Kiki reads; RENDER is runtime renderer presentation (or -- when this "
        L"path is unused); DRAW is the ROM window paint rate. Healthy stages "
        L"often match, so equal numbers are expected rather than duplicated counters.");
    SendMessageW(tooltip, TTM_ADDTOOLW, 0,
                 reinterpret_cast<LPARAM>(&info));
    SendMessageW(tooltip, TTM_SETMAXTIPWIDTH, 0, 520);
    SendMessageW(tooltip, TTM_ACTIVATE,
                 !context->owner->settings || context->owner->settings->showFps,
                 0);
    return tooltip;
}

void roundChildWindow(HWND child, int logicalRadius) {
    tool_chrome::roundChildWindow(child, logicalRadius);
}

int toolHeaderHeight(HWND window) {
    return tool_chrome::headerHeight(window);
}

void applyToolChrome(Context *context) {
    if (!context || !context->window || usesNativeFrame(context->kind)) return;
    tool_chrome::applyFrame(context->window, toolTheme(context));
}

}  // namespace kiki::native::workspace
