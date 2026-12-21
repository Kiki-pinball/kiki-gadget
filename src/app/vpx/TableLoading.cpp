#include "../KikiGadgetOperations.h"
#include "modules/runtime/sessions/TableLoadingState.h"
#include "VpxRuntimeChoice.h"

namespace kiki::gadget_app {

void explainTableRetry(AppState *state, const std::wstring &reason) {
    state->vpxLoading = false;
    state->vpxLoadingProgress.close(false);
    const std::wstring message = reason +
        L"\r\n\r\nAfter resolving this, choose Play again to retry. "
        L"The cogwheel's Open VPX log (vpinball.log) may contain more detail.";
    state->log.write(L"[table-loading] " + reason);
    appendStatus(state, reason + L" Choose Play again to retry.");
    if (state->managedVpxProcess &&
        WaitForSingleObject(state->managedVpxProcess, 0) == WAIT_OBJECT_0)
        finishManagedVpxSession(state);
    const auto *table = selectedSimpleTable(state);
    const bool canLaunch = table && !state->managedVpxProcess &&
        kiki::native::regularFile(selectedTableFile(state, *table)) &&
        kiki::native::regularFile(findVpxExecutable(state));
    if (canLaunch) {
        if (kiki::native::choice::showConfirmation(state->window, L"Table did not finish loading",
                L"Launch anyway?", reason +
                L"\r\n\r\nLaunch anyway opens the table in VPX using its existing settings. "
                L"It skips Gadget's save backup, managed topper and IC settings, and live tools. "
                L"Features already configured in VPX may still run.",
                {{1, L"Launch anyway", L"Use the table's existing VPX settings"}},
                L"Keep the game closed", dialogTheme(state)) == 1)
            launchSelectedTableDirectly(state);
    } else {
        kiki::native::notice::show(state->window, message.c_str(),
            L"Table did not finish loading", MB_OK | MB_ICONINFORMATION);
    }
}

void beginTableLoading(AppState *state, const std::wstring &table) {
    state->vpxLoading = true;
    state->vpxLoadingSlow = false;
    state->vpxLoadingStarted = GetTickCount64();
    state->vpxLoadingTable = table;
    state->vpxLoadingProgress.show(GetModuleHandleW(nullptr), state->window,
        L"Loading table", state->workbench.launchpadPalette, [state] {
            state->vpxLoadingProgress.close(false);
            appendStatus(state, L"The loading indicator was dismissed. VPX continues loading in the background.");
        }, native::progress_popup::OwnerMode::KeepInteractive);
    state->vpxLoadingProgress.setStatus(L"Loading Visual Pinball…",
        table + L"\r\nWaiting for the table's Kiki session. Close this indicator to wait in the background.");
    state->vpxLoadingProgress.setIndeterminate(true);
    state->vpxLoadingProgress.setCancelText(L"Hide");
    if (HWND popup = state->vpxLoadingProgress.handle()) UpdateWindow(popup);
    appendStatus(state, L"Loading table: " + table);
}

void serviceTableLoading(AppState *state) {
    finishVpxSaveSnapshot(state);
    finishVpxLaunchPreparation(state);
    if (!state->vpxLoading || !state->managedVpxProcess) return;
    const auto session = state->remoteSession.snapshot();
    using kiki::native::table_loading::Update;
    const Update update = kiki::native::table_loading::evaluate(
        WaitForSingleObject(state->managedVpxProcess, 0) == WAIT_TIMEOUT,
        session.connected,
        state->remoteSession.running(),
        GetTickCount64() - state->vpxLoadingStarted);
    if (update == Update::ProcessExited) {
        DWORD exitCode = 0;
        GetExitCodeProcess(state->managedVpxProcess, &exitCode);
        explainTableRetry(state,
            std::wstring(L"Visual Pinball closed before the table's Kiki session connected. ") +
            L"Windows reported exit code " + std::to_wstring(exitCode) +
            L". Gadget cannot determine the table error from that code alone.");
    } else if (update == Update::Connected) {
        state->vpsPlays.session.connected = true;
        state->vpxLoading = false;
        state->vpxLoadingProgress.close(false);
        appendStatus(state, L"Table loaded; Kiki connected: " + state->vpxLoadingTable);
    } else if (update == Update::ConnectionFailed) {
        explainTableRetry(state, L"Visual Pinball is open, but its Kiki control connection failed: " +
            session.status + L". Close that VPX session and check its table/plugin settings.");
    } else if (!state->vpxLoadingSlow && update == Update::Slow) {
        state->vpxLoadingSlow = true;
        state->vpxLoadingProgress.setStatus(L"Still waiting for the table…",
            L"Large tables can take time. Check VPX for a hidden error dialog. "
            L"If VPX reports a failure, close it, resolve the error, and choose Play again.");
        appendStatus(state, L"Still loading " + state->vpxLoadingTable +
            L". Check Visual Pinball for an error dialog; loading is not yet confirmed.");
    }
}
} // namespace kiki::gadget_app
