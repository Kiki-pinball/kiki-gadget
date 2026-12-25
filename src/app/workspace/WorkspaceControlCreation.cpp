#include "WorkspaceWindowOperations.h"

namespace kiki::native::workspace {

void refreshTopperRuntimeControls(Context *context) {
    if (!context || context->kind != Kind::Topper || !context->window ||
        !context->owner->settings)
        return;
    SendMessageW(GetDlgItem(context->window, IdTopperEnabled), BM_SETCHECK,
                 context->owner->settings->topperEnabled
                     ? BST_CHECKED : BST_UNCHECKED, 0);
    const workbench::GameSelection *game = workbench::findGameSelection(
        *context->owner->settings, context->owner->runtimeIdentity, context->owner->tableDirectory);
    const bool overridden = game &&
        workbench::runtimeOverride(
            game->runtimeOverrides, workbench::RuntimeToggle::Topper) >= 0;
    const bool hasTopper = gameHasTopper(context->owner);
    std::wstring warning;
    if (!hasTopper)
        warning = L"This game has no known topper layout. The global setting is still saved.";
    if (overridden) {
        if (!warning.empty()) warning += L"  ";
        warning += L"This game overrides the global setting.";
    }
    SetWindowTextW(
        GetDlgItem(context->window, IdTopperOverrideWarning),
        warning.c_str());
}

void createLightControls(Context *context) {
        HWND bloom = addChild(
            context, TRACKBAR_CLASSW, L"",
            TBS_HORZ | TBS_AUTOTICKS | WS_TABSTOP,
            IdPlayfieldBloom);
        SendMessageW(bloom, TBM_SETRANGEMIN, FALSE, 5);
        SendMessageW(bloom, TBM_SETRANGEMAX, FALSE, 100);
        SendMessageW(bloom, TBM_SETPAGESIZE, 0, 5);
        SendMessageW(bloom, TBM_SETPOS, TRUE,
                     context->bloomPercent);
        loadPlayfield(context);
        context->lampRows = liveLamps(context);
}

void createExpressionControls(Context *context) {
        HWND bloom = addChild(
            context, TRACKBAR_CLASSW, L"",
            TBS_HORZ | TBS_AUTOTICKS | WS_TABSTOP,
            IdPlayfieldBloom);
        SendMessageW(bloom, TBM_SETRANGEMIN, FALSE, 5);
        SendMessageW(bloom, TBM_SETRANGEMAX, FALSE, 100);
        SendMessageW(bloom, TBM_SETPAGESIZE, 0, 5);
        SendMessageW(bloom, TBM_SETPOS, TRUE, context->bloomPercent);
        loadPlayfield(context);
        context->lampRows = liveTopperLamps(context);
}

void createTopperControls(Context *context) {
        HWND enabled = addChild(
            context, L"BUTTON", L"Make a topper available to supported games",
            BS_AUTOCHECKBOX | WS_TABSTOP, IdTopperEnabled);
        SendMessageW(enabled, BM_SETCHECK,
                     context->owner->settings &&
                             context->owner->settings->topperEnabled
                         ? BST_CHECKED : BST_UNCHECKED, 0);
        addChild(context, L"STATIC", L"", SS_LEFT | SS_NOPREFIX,
                 IdTopperOverrideWarning);
        HWND bloom = addChild(
            context, TRACKBAR_CLASSW, L"",
            TBS_HORZ | TBS_AUTOTICKS | WS_TABSTOP,
            IdPlayfieldBloom);
        SendMessageW(bloom, TBM_SETRANGEMIN, FALSE, 5);
        SendMessageW(bloom, TBM_SETRANGEMAX, FALSE, 100);
        SendMessageW(bloom, TBM_SETPAGESIZE, 0, 5);
        SendMessageW(bloom, TBM_SETPOS, TRUE, context->bloomPercent);
        loadPlayfield(context);
        context->lampRows = liveTopperLamps(context);
        const remote::Snapshot attached = context->owner->remoteSession
            ? context->owner->remoteSession->snapshot()
            : remote::Snapshot{};
        context->deviceRows = liveTopperServos(context, attached);
        refreshTopperRuntimeControls(context);
}

void createMechanismControls(Context *context) {
        HWND bloom = addChild(
            context, TRACKBAR_CLASSW, L"",
            TBS_HORZ | TBS_AUTOTICKS | WS_TABSTOP,
            IdPlayfieldBloom);
        SendMessageW(bloom, TBM_SETRANGEMIN, FALSE, 5);
        SendMessageW(bloom, TBM_SETRANGEMAX, FALSE, 100);
        SendMessageW(bloom, TBM_SETPAGESIZE, 0, 5);
        SendMessageW(bloom, TBM_SETPOS, TRUE,
                     context->bloomPercent);
        loadPlayfield(context);
        const remote::Snapshot attached = context->owner->remoteSession
            ? context->owner->remoteSession->snapshot()
            : remote::Snapshot{};
        context->deviceRows = liveMechanisms(context, attached);
}

void createWorkspaceControls(Context *context) {
    HWND window = context->window;
    BOOL dark = TRUE;
    DwmSetWindowAttribute(window, 20, &dark, sizeof(dark));
    refreshThemeBrushes(context);
    tool_chrome::addAlwaysOnTopMenuItem(window);
    if (!usesNativeFrame(context->kind)) {
        applyToolChrome(context);
        addChild(context, L"BUTTON", L"Pin window",
                 BS_PUSHBUTTON, IdWindowPin);
        addChild(context, L"BUTTON", L"Close window",
                 BS_PUSHBUTTON, IdWindowClose);
        if (usesPlayfieldView(context->kind)) {
            addChild(context, L"BUTTON", L"Layout editor", BS_PUSHBUTTON,
                     IdPlayfieldLayoutEditor);
            addChild(context, L"BUTTON", L"Reload", BS_PUSHBUTTON,
                     IdPlayfieldReload);
        }
    } else if (context->kind == Kind::Rom) {
        context->fpsTooltip = addFpsOverlayTooltip(context);
    }
    switch (context->kind) {
        case Kind::Palette: createPaletteControls(context); break;
        case Kind::Switches: createSwitchControls(context); break;
        case Kind::Lights: createLightControls(context); break;
        case Kind::Topper: createTopperControls(context); break;
        case Kind::Expression: createExpressionControls(context); break;
        case Kind::Mechanisms: createMechanismControls(context); break;
        case Kind::Devices: createDeviceControls(context); break;
        case Kind::Charts: createChartControls(context); break;
        case Kind::Playtests: createPlaytestControls(context); break;
        case Kind::Rom: break;
        case Kind::SecondDisplay: break;
    }
    /* Lists and combos created above pick up their themed painting here. */
    refreshThemeBrushes(context);
}

}  // namespace kiki::native::workspace
