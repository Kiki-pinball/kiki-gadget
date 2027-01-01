#include "TableActions.h"
#include "GamePreparationPaths.h"
#include "modules/runtime/sessions/TableRegistration.h"
#include "KikiGadgetOperations.h"
#include "modules/runtime/host/LinkedPlatforms.h"
#include "SystemTableSelection.h"
#include "modules/runtime/packages/SystemTableSetup.h"
#include "modules/runtime/packages/NativeGamePackage.h"
#include "modules/runtime/sessions/ManagedVpxSession.h"

namespace kiki::gadget_app {

bool selectRuntimeForSimpleTable(AppState *state,
                                 const kiki::native::TableEntry &table) {
    if (table.integration != TableIntegration::Kiki ||
        (!state->setupSelections.runtimeWasSelected() && !confirmRuntimeForUse(state))) return false;
    std::wstring rootPath = selectedRomRoot(state, table);
    auto root = rootPath.empty() ? kiki::native::inspect::RootReport{}
                                 : inspectRootForListing(state, rootPath);
    if (!kiki::native::rom_launch::extractedRootCanRun(root)) {
        if (!chooseRomRootForTable(state, table)) return false;
        rootPath = selectedRomRoot(state, table);
        root = inspectRootForListing(state, rootPath);
    }
    if (explainAndRejectMismatchedRom(state, table, root)) return false;
    if (root.runtime.platform == "spike1") {
        kiki::native::notice::show(state->window,
            L"Spike 1 games run through Visual Pinball and PinMAME. Select the VPX table and use Run in VPX.",
            L"Use Visual Pinball for this game", MB_OK | MB_ICONINFORMATION);
        return false;
    }
    LaunchSettings selected;
    if (!settingsFromRoot(root, table, state->paths, &selected,
                          state->probe.path)) {
        kiki::native::notice::show(state->window,
                    L"The selected ROM has no usable game executable.",
                    L"ROM test is not ready", MB_OK | MB_ICONWARNING);
        return false;
    }
    gamePreparationPaths(selectedTableFile(state, table), table.profileId, selected)
        .useMatchingTableState(selected);
    const std::wstring runtime =
        state->setupSelections.selectedRuntimeLibrary;
    const std::wstring codec = state->settings.openH264Path;
    // Debug logging is one global switch; a Test Boot keeps it as-is.
    const bool debugLogs = state->settings.debugLogs;
    state->settings = selected;
    state->settings.showStartupMessages = kiki::native::workbench::gameShowsStartupMessages(
        gameSelection(state, table, false), root.runtime.platform);
    state->settings.runtimePath = runtime;
    state->settings.openH264Path = codec;
    state->settings.debugLogs = debugLogs;
    writeSettingsToControls(state);
    // startRuntime saves the final launch settings once, after preflight.
    return true;
}

void saveSimpleRomOptions(AppState *state) {
    const LRESULT selected = SendMessageW(GetDlgItem(state->window,
                                                     IdSimpleRomMode),
                                          CB_GETCURSEL, 0, 0);
    const std::wstring mode = selected == 1 ? L"borderless" :
        selected == 2 ? L"fullscreen" :
        selected == 3 ? L"borderless-fullscreen" :
        selected == 4 ? L"specific-size" : L"resizable";
    const auto width = std::clamp(
        _wtoi(controlText(state->window, IdSimpleRomWidth).c_str()), 320, 7680);
    const auto height = std::clamp(
        _wtoi(controlText(state->window, IdSimpleRomHeight).c_str()), 200, 4320);
    auto &options = state->workbench;
    if (options.romPresentation == mode && options.romWidth == width && options.romHeight == height) return;
    options.romPresentation = mode;
    options.romWidth = width;
    options.romHeight = height;
    kiki::native::workbench::saveRomPresentation(state->paths, options);
}

void runSelectedRomForTinkering(AppState *state, ULONGLONG requestedAt) {
    if (!state || state->runtime->running() || (state->romStart.busy() || (state->vpxSaveSnapshot.busy() || state->vpxLaunchPreparation.busy()))) return;
    // Gate before any deferred callback is registered, so nothing starts by itself later.
    if (refuseLaunchForSystemGame(state)) return;
    const auto resume = [state, requestedAt] { runSelectedRomForTinkering(state, requestedAt); };
    if (waitForSelectedGamePreparation(state, resume)) return;
    const auto *table = selectedSimpleTable(state);
    if (!table) return;
    const auto root = selectedRomRoot(state, *table);
    // Only an unregistered table continues through ordinary discovery.
    namespace launch = kiki::native::table_launch;
    const auto tableFile = selectedTableFile(state, *table);
    std::wstring registeredProfile, registrationError;
    const bool registered = !tableFile.empty() && kiki::table_actions::lookup(
        state->paths.dataRoot, tableFile, registeredProfile, registrationError);
    const auto registration = launch::classify(registered, registrationError.empty());
    if (registration == launch::Registration::Invalid) {
        kiki::native::notice::show(state->window, registrationError.c_str(),
                                   L"ROM test is not ready", MB_OK | MB_ICONWARNING);
        return;
    }
    if (registration == launch::Registration::Valid) {
        startSystemRuntime(state, table->title, tableFile, requestedAt);
        return;
    }
    const bool runtimeSelected = state->setupSelections.runtimeWasSelected();
    beginRomLoading(state, table->title);
    if (!selectRuntimeForSimpleTable(state, *table)) { finishRomLoading(state); return; }
    state->settings.runtimeOptions =
        kiki::native::rom_launch::effectiveRuntimeOptions(
            state->workbench, gameSelection(state, *table, false));
    // Selection and preparation already refreshed the gallery and tool scope.
    // Refresh again only if launch had to resolve a different selection.
    if (!runtimeSelected || root != state->settings.sysrootPath) {
        refreshSimpleSelection(state);
        if (waitForSelectedGamePreparation(state, resume)) {
            finishRomLoading(state);
            return;
        }
    }
    startRuntime(state, requestedAt);
    if (!(state->romStart.busy() || (state->vpxSaveSnapshot.busy() || state->vpxLaunchPreparation.busy()))) finishRomLoading(state);
}

void setupSelectedRom(AppState *state) {
    if (!state || state->runtime->running()) return;
    if (chooseRomRootForSelected(state)) {
        refreshSimpleSelection(state);
    }
}

// Only the setup started by Launch carries a table through the import workers.
void resumeTableLaunch(AppState *state, const std::wstring &launchTable, const std::wstring &romRoot) {
    if (launchTable.empty() || romRoot.empty()) return;
    const auto stillSelected = [state, launchTable, romRoot] {
        const auto *table = selectedSimpleTable(state);
        return table && !state->closeDeadline && !state->closeAccepted &&
            !state->managedVpxProcess && !state->runtime->running() && !state->remoteSession.running() &&
            !state->extractionRunning && selectedTableUsesKiki(state) &&
            samePath(selectedTableFile(state, *table), launchTable) &&
            samePath(selectedRomRoot(state, *table), romRoot);
    };
    if (!stillSelected()) return;
    const auto resume = [state, stillSelected] {
        if (!stillSelected()) return;
        if (!selectedRomReady(state) || !state->gamePreparationStatus.error().empty()) {
            appendStatus(state, L"Check the selected ROM, then choose Set up & launch in VPX.");
            return;
        }
        runInVpxAction(state);
    };
    if (!waitForSelectedGamePreparation(state, resume)) resume();
}

void setupSelectedGame(AppState *state, const std::wstring &launchTable) {
    const auto *table = selectedSimpleTable(state);
    if (!table) return;
    // Never dead-end on the cached folder scan: it can lag a .vpx the user
    // just moved into the game's folder. When no table file is selected yet,
    // auto-pick the only discovered one; otherwise let the user choose the
    // .vpx directly instead of insisting the folder has none.
    if (selectedTableFile(state, *table).empty()) {
        const auto *selection = gameSelection(state, *table, false);
        if (table->tableFiles.size() == 1 && !(selection && selection->manualTableSelection)) {
            if (!prepareInstalledTableChoice(state, *table, table->tableFiles.front())) return;
            auto previous = state->workbench.gameSelections;
            gameSelection(state, *table, true)->tableFile = table->tableFiles.front();
            state->tableIntegrationsCurrent = false;
            std::wstring error;
            if (!kiki::native::workbench::saveSettings(state->paths, state->workbench, &error)) {
                state->workbench.gameSelections = std::move(previous);
                appendStatus(state, L"Could not save the table selection. " + error);
            }
            refreshSimpleSelection(state);
        } else {
            chooseTableFileForSelected(state);
            refreshSimpleSelection(state);
            return;
        }
        return;
    }
    const auto tableFile = selectedTableFile(state, *table);
    if (!selectedTableUsesKiki(state)) return;
    const std::wstring rootPath = selectedRomRoot(state, *table);
    if (!kiki::native::rom_launch::extractedRootCanRun(
            inspectRootForListing(state, rootPath))) {
        const int answer = kiki::native::choice::show(state->window, L"Game files",
            L"Where are the ROM files for this table?",
            launchTable.empty() ? L"Choose the ROM that matches this table."
                                : L"Setup will continue to VPX after Kiki checks the ROM.",
            {{1, L"Install from a file", L"Choose a ROM set, SD card image or game package"},
             {2, L"Use an existing ROM", L"Select game files already on this computer"}},
            1, dialogTheme(state));
        const auto *selected = selectedSimpleTable(state);
        if (!selected || !samePath(selectedTableFile(state, *selected), tableFile)) return;
        if (answer == 1) {
            beginManualExtractionForSelected(state, launchTable);
            return;
        }
        if (answer != 2 || !chooseRomRootForSelected(state)) return;
    }
    refreshSimpleSelection(state);
    if (const auto *selected = selectedSimpleTable(state))
        resumeTableLaunch(state, launchTable, selectedRomRoot(state, *selected));
}

}  // namespace kiki::gadget_app
