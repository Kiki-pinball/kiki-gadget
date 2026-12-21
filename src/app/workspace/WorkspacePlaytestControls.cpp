#include "WorkspaceWindowOperations.h"

namespace kiki::native::workspace {

void createPlaytestControls(Context *context) {
    HWND window = context->window;
        addChild(context, L"EDIT", L"",
                 ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY | WS_VSCROLL,
                 IdPlaytestDescription);
        addChild(context, L"STATIC", L"Show", SS_LEFT | SS_CENTERIMAGE,
                 IdPlaytestScopeLabel);
        addChild(context, WC_COMBOBOXW, L"",
                 CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
                 IdPlaytestScope);
        HWND scope = GetDlgItem(window, IdPlaytestScope);
        SendMessageW(scope, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"This game"));
        SendMessageW(scope, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"All games"));
        SendMessageW(scope, CB_SETCURSEL, context->playtestAllGames ? 1 : 0, 0);
        addChild(context, L"STATIC", L"Output & results", SS_LEFT | SS_CENTERIMAGE,
                 IdPlaytestResultsLabel);
        addChild(context, L"BUTTON", L"Switch Matrix", BS_PUSHBUTTON,
                 IdPlaytestSwitches);
        addChild(context, L"BUTTON", L"Device Inventory", BS_PUSHBUTTON,
                 IdPlaytestDevices);
        addChild(context, L"STATIC", L"Scenario", SS_LEFT | SS_CENTERIMAGE,
                 IdPlaytestScenarioLabel);
        addChild(context, L"STATIC", L"Action", SS_LEFT | SS_CENTERIMAGE,
                 IdPlaytestActionLabel);
        addChild(context, WC_COMBOBOXW, L"",
                 CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
                 IdPlaytestScenario);
        addChild(context, WC_COMBOBOXW, L"",
                 CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
                 IdPlaytestAction);
        addChild(context, L"BUTTON", L"Run", BS_PUSHBUTTON,
                 IdPlaytestRun);
        addChild(context, L"BUTTON", L"Restart & Run", BS_PUSHBUTTON,
                 IdPlaytestRestartRun);
        addChild(context, L"BUTTON", L"Stop", BS_PUSHBUTTON,
                 IdPlaytestStop);
        addChild(context, L"BUTTON", L"Reload", BS_PUSHBUTTON,
                 IdPlaytestReload);
        addChild(context, L"BUTTON", L"New Template", BS_PUSHBUTTON,
                 IdPlaytestNew);
        addChild(context, L"BUTTON", L"Open Folder", BS_PUSHBUTTON,
                 IdPlaytestFolder);
        addChild(context, L"EDIT", L"baseline",
                 ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP,
                 IdCheckpointName);
        addChild(context, L"BUTTON", L"Save state", BS_PUSHBUTTON,
                 IdCheckpointSave);
        addChild(context, WC_COMBOBOXW, L"",
                 CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
                 IdCheckpointList);
        addChild(context, L"BUTTON", L"Restore state", BS_PUSHBUTTON,
                 IdCheckpointRestore);
        addChild(context, L"BUTTON", L"Drop state", BS_PUSHBUTTON,
                 IdCheckpointDrop);
        addChild(context, L"EDIT", L"",
                 ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY |
                     WS_VSCROLL,
                 IdPlaytestDetail);
        setEnabledIfChanged(GetDlgItem(window, IdPlaytestStop), false);
        setEnabledIfChanged(GetDlgItem(window, IdCheckpointRestore), false);
        setEnabledIfChanged(GetDlgItem(window, IdCheckpointDrop), false);
        reloadPlaytests(context);
        refreshCheckpointControls(context);
}

}  // namespace kiki::native::workspace
