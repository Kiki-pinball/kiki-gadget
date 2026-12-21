#include "WorkspaceWindowOperations.h"
#include "WorkspacePaletteRouting.h"

namespace kiki::native::workspace {

static LRESULT CALLBACK paletteButtonProc(HWND button, UINT message, WPARAM wp, LPARAM lp,
                                          UINT_PTR id, DWORD_PTR hot) {
    if (message == WM_MOUSEMOVE && !hot) {
        TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, button, 0};
        if (TrackMouseEvent(&track)) {
            SetWindowSubclass(button, paletteButtonProc, id, 1);
            InvalidateRect(button, nullptr, FALSE);
        }
    } else if (message == WM_MOUSELEAVE) {
        SetWindowSubclass(button, paletteButtonProc, id, 0);
        InvalidateRect(button, nullptr, FALSE);
    } else if (message == WM_NCDESTROY) {
        RemoveWindowSubclass(button, paletteButtonProc, id);
    }
    return DefSubclassProc(button, message, wp, lp);
}

void createPaletteControls(Context *context) {
    HWND window = context->window;
    for (int id : {IdWindowPin, IdWindowClose}) {
        HWND control = GetDlgItem(window, id);
        SetWindowSubclass(control, paletteButtonProc, 1, 0);
        addControlTooltip(window, control, id == IdWindowPin ? L"Always on top" : L"Close Toolkit");
    }
    auto button = [&](int id, const wchar_t *label, const wchar_t *tip = nullptr) {
        HWND control = addChild(context, L"BUTTON", label, BS_PUSHBUTTON | WS_TABSTOP, id);
        SetWindowSubclass(control, paletteButtonProc, 1, 0);
        if (tip) addControlTooltip(window, control, tip);
        return control;
    };
    auto *owner = context->owner;
    addChild(context, L"STATIC", owner->gameTitle.c_str(), SS_OWNERDRAW, IdPaletteGame);
    addChild(context, L"STATIC", L"Stopped", SS_OWNERDRAW, IdPaletteGameStatus);
    addChild(context, L"STATIC", sessionClockText(owner).c_str(), SS_OWNERDRAW, IdPaletteClock);
    button(IdPaletteCollapse, L"Collapse to icons", LPSTR_TEXTCALLBACKW);
    button(IdPaletteChooseGame, L"Game library", L"Show the game library");
    button(IdPaletteAutoOpen, !owner->settings || owner->settings->autoOpenToolkit
            ? L"Open Toolkit automatically: on" : L"Open Toolkit automatically: off",
            L"Open Toolkit automatically with Run ROM and managed VPX sessions. "
            L"When off, use Toolkit in the game library.");
    for (const auto &tool : kPaletteTools) {
        HWND control = button(tool.id, tool.label, tool.label);
        if ((tool.id == IdPaletteTopper && !(owner->runtime && owner->runtime->running())) ||
            (tool.id == IdPaletteExpression && !owner->expressionLightingAvailable) ||
            (tool.id == IdPaletteSecondScreen && !owner->secondScreenAvailable()))
            ShowWindow(control, SW_HIDE);
    }
    HWND run = button(IdPaletteLaunchVpx, owner->runInVpxLabel.c_str(), LPSTR_TEXTCALLBACKW);
    EnableWindow(run, owner->runInVpxEnabled);
    button(IdPalettePause, L"Pause ROM", L"Pause or resume the local ROM");
    button(IdPaletteStop, L"Stop ROM", L"Stop the local ROM");
    button(IdPaletteFps, owner->settings && !owner->settings->showFps ? L"FPS Off" : L"FPS On",
           L"Toggle the ROM-window FPS pipeline. SRC is runtime publication, HOST is Kiki acquisition, "
           L"RENDER is runtime presentation when used, and DRAW is window painting.");
    updatePaletteSession(context);
}

bool updatePaletteSession(Context *context) {
    const auto *owner = context->owner;
    const bool vpx = owner->remoteSession && owner->remoteSession->running();
    const bool rom = localRomActive(context);
    const bool paused = rom && owner->runtime->paused();
    const auto item = [&](int id) { return GetDlgItem(context->window, id); };
    setTextIfChanged(item(IdPaletteGameStatus), vpx ? L"VPX attached" :
        paused ? L"Paused" : rom ? L"ROM running" : L"Stopped");
    setTextIfChanged(item(IdPalettePause), paused ? L"Resume ROM" : L"Pause ROM");
    bool changed = false;
    const auto show = [&](int id, bool visible) {
        HWND child = item(id);
        if (((GetWindowLongPtrW(child, GWL_STYLE) & WS_VISIBLE) != 0) == visible) return;
        ShowWindow(child, visible ? SW_SHOWNA : SW_HIDE);
        changed = true;
    };
    show(IdPalettePause, rom && owner->runtime->canPause());
    show(IdPaletteStop, rom);
    show(IdPaletteRomControls, rom);
    setTextIfChanged(item(IdPaletteRomControls), context->owner->context(Kind::Rom)->romControls
        ? L"Hide Controls" : L"ROM Controls");
    const bool expanded = !context->paletteCollapsed;
    setTextIfChanged(item(IdPaletteCollapse), expanded ? L"Collapse to icons" : L"Show tool labels");
    for (int id : {IdPaletteGame, IdPaletteChooseGame, IdPaletteAutoOpen, IdPaletteClock})
        show(id, expanded);
    show(IdPaletteFps, expanded && !vpx);
    return changed;
}

}  // namespace kiki::native::workspace
