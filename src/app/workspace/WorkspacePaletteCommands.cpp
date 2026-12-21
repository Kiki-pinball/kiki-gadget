#include "WorkspaceWindowOperations.h"
#include "WorkspacePaletteRouting.h"

namespace kiki::native::workspace {

bool handlePaletteCommand(Context *context, int id, WPARAM wParam) {
    HWND window = context->window;
    (void)wParam;
    if (id == IdPaletteRomControls) {
        auto *rom = context->owner->context(Kind::Rom);
        if (context->kind == Kind::Palette && rom->window && localRomActive(rom)) {
            setRomControls(rom, !rom->romControls);
            updatePaletteSession(context);
            InvalidateRect(GetDlgItem(window, id), nullptr, FALSE);
            if (rom->romControls) {
                if (IsIconic(rom->window)) ShowWindow(rom->window, SW_RESTORE);
                SetForegroundWindow(rom->window);
            }
        }
        return true;
    }
    if (id == IdPaletteCollapse) {
        togglePaletteMode(context);
        return true;
    }
    if (id == IdPaletteAutoOpen) {
        auto *settings = context->owner->settings;
        if (!settings || !context->owner->paths) return true;
        settings->autoOpenToolkit = !settings->autoOpenToolkit;
        std::wstring error;
        if (!workbench::saveSettings(*context->owner->paths, *settings, &error)) {
            settings->autoOpenToolkit = !settings->autoOpenToolkit;
            notice::show(window, error.c_str(), L"Toolkit preference was not saved", MB_OK | MB_ICONWARNING);
        }
        HWND button = GetDlgItem(window, id);
        SetWindowTextW(button, settings->autoOpenToolkit
            ? L"Open Toolkit automatically: on" : L"Open Toolkit automatically: off");
        InvalidateRect(button, nullptr, FALSE);
        return true;
    }
    if (id == IdPalettePause || id == IdPaletteStop) {
        auto *runtime = context->owner->runtime;
        if (!runtime || !runtime->running() ||
            (context->owner->remoteSession && context->owner->remoteSession->running())) return true;
        if (id == IdPaletteStop) {
            PostMessageW(context->owner->mainWindow, kRomWindowClosedMessage, 0, 0);
        } else if (runtime->canPause()) {
            if (!runtime->setPaused(!runtime->paused())) {
                notice::show(window, L"The running game did not accept the pause or resume request.",
                             L"ROM controls", MB_OK | MB_ICONWARNING);
                return true;
            }
            updatePaletteSession(context);
            InvalidateRect(GetDlgItem(window, id), nullptr, FALSE);
        }
        return true;
    }
    if (id == IdPaletteChooseGame) {
        ShowWindow(context->owner->mainWindow, SW_RESTORE);
        SetForegroundWindow(context->owner->mainWindow);
        return true;
    }
    if (id == IdWindowPin) {
        context->owner->setPinned(
            context, !context->owner->isPinned(context));
        return true;
    }
    if (id == IdWindowClose) {
        PostMessageW(window, WM_CLOSE, 0, 0);
        return true;
    }
    if (id == IdPaletteLights || id == IdPaletteMechanisms || id == IdPaletteLedReplay) {
        toggleLayoutEditor(context, id == IdPaletteLights ? L"lights" :
            id == IdPaletteMechanisms ? L"mechanisms" : L"replay");
        return true;
    }
    if (id == IdPaletteLogs) {
        PostMessageW(context->owner->mainWindow, kOpenLogsMessage, 0, 0);
        return true;
    }
    ToolWindow toolWindow;
    if (toolWindowForPaletteControl(id, &toolWindow)) {
        toggleTool(context->owner, toolWindow);
        return true;
    }
    if (id == IdPaletteLayoutEditor) {
        toggleLayoutEditor(context);
        return true;
    }
    if (id == IdPaletteLaunchVpx) {
        PostMessageW(context->owner->mainWindow,
                     kManagedVpxLaunchMessage, 0, 0);
        return true;
    }
    if (id == IdPaletteFps && context->owner->settings) {
        context->owner->settings->showFps =
            !context->owner->settings->showFps;
        SetWindowTextW(
            GetDlgItem(window, IdPaletteFps),
            context->owner->settings->showFps ? L"FPS On" : L"FPS Off");
        workbench::saveSettings(*context->owner->paths,
                                *context->owner->settings, nullptr);
        InvalidateRect(GetDlgItem(window, IdPaletteFps), nullptr,
                       FALSE);
        Context *rom = context->owner->context(Kind::Rom);
        if (rom->fpsTooltip)
            SendMessageW(rom->fpsTooltip, TTM_ACTIVATE,
                         context->owner->settings->showFps, 0);
        if (rom->window) InvalidateRect(rom->window, nullptr, FALSE);
        return true;
    }
    return false;
}

}  // namespace kiki::native::workspace
