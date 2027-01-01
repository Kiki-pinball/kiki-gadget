#include "UiStrings.h"
#include "modules/runtime/packages/SystemTableSetup.h"
#include "KikiGadgetOperations.h"
#include "modules/vpx/saves/SaveSnapshots.h"
#include "modules/launchpad/dashboard/VpxNextStep.h"
#include "GallerySizing.h"
#include "TableIntegration.h"
#include "vpx/VpxRuntimeChoice.h"
#include "../modules/game_library/paths/NearbyFolder.h"

namespace kiki::gadget_app {

void runInVpxAction(AppState *state) {
    if (!state || !state->libraryAvailable() || state->startupLoading) return;
    if (const auto *selected = selectedSimpleTable(state)) {
        const auto file = selectedTableFile(state, *selected);
        if (!file.empty() && !kiki::native::regularFile(file)) {
            kiki::native::notice::show(state->window, (L"Cannot open the saved table file.\r\n" + file).c_str(),
                                       L"VPX table unavailable", MB_OK | MB_ICONWARNING);
            return;
        }
    }
    identifyTableForLaunch(state);
    if (!state->setupReady() && selectedTableUsesKiki(state)) {
        runGuidedSetup(state);
        return;
    }
    // Gate before any deferred callback is registered, so nothing launches by itself later.
    if (refuseLaunchForSystemGame(state)) return;
    if (waitForSelectedGamePreparation(state, [state] { runInVpxAction(state); })) return;
    state->vpxActionPulseStarted = 0;
    state->vpxActionPulsePending.clear();
    KillTimer(state->window, kVpxNextStepTimer);
    const auto *table = selectedSimpleTable(state);
    if (table && selectedTableUsesKiki(state) &&
        (table->standaloneExtractedRoot || selectedTableFile(state, *table).empty())) {
        const std::wstring gameDirectory = table->directory;
        int choice = 2;
        if (state->sharedAccess) {
            choice = kiki::native::choice::show(state->window,
                L"Install a VPX table", L"Choose a table for this game",
                L"The ROM runs the game software. A VPX table adds the playfield.",
                {{1, L"Browse shared tables", L"Look for a table on Kiki's Google Drive"},
                 {2, L"Use a table I already have", L"Choose an existing .vpx file"}},
                1, dialogTheme(state));
        }
        table = selectedSimpleTable(state);
        if (!table || !samePath(table->directory, gameDirectory)) return;
        if (choice == 1) showSelectedGameDriveTables(state);
        else if (choice == 2) {
            if (table->standaloneExtractedRoot) configureSelectedStandaloneRootForVpx(state, true);
            else if (chooseTableFileForSelected(state)) refreshSimpleSelection(state);
        }
    } else if (table && !selectedTableFile(state, *table).empty()) launchSelectedTable(state);
    else setupSelectedGame(state);
}

void refreshRunInVpxAction(AppState *state) {
    const auto *table = selectedSimpleTable(state);
    const auto path = table ? selectedTableFile(state, *table) : std::wstring();
    const bool needsTable = !table || table->standaloneExtractedRoot || path.empty();
    const bool unidentified = table && !needsTable && table->integration == TableIntegration::Unknown;
    const bool editorBypass = kiki::native::game_readiness::editorBypassAvailable(
        state->workbench.vpxEditorLaunch, !path.empty(), selectedVpxReady(state));
    const auto step = kiki::native::vpx_next_step::describe(table != nullptr,
        selectedTableUsesKiki(state), !needsTable, selectedVpxReady(state),
        editorBypass, unidentified, state->tableIntegrationScan.busy(), selectedRomReady(state));
    const auto label = state->vpxLaunchPreparation.busy() ? L"Preparing game..."
        : state->vpxSaveSnapshot.busy() ? L"Preparing game saves..."
        : state->gamePreparationStatus.loading() ? L"Loading game data..."
        : step.label;
    const std::wstring message = state->gamePreparationStatus.loading()
        ? L"Preparing the next step..." : !state->gamePreparationStatus.error().empty()
        ? L"Game data needs attention. Use the information button at the top right for details, or refresh to retry."
        : step.message;
    if (state->vpxNextStepMessage != message) {
        state->vpxNextStepMessage = message;
        if (HWND card = GetDlgItem(state->window, IdSimpleAddGameCard))
            InvalidateRect(card, nullptr, FALSE);
    }
    state->vpxInstallTableAction = step.install;
    const bool enabled = table && state->libraryAvailable() && !state->startupLoading && !(state->vpxSaveSnapshot.busy() || state->vpxLaunchPreparation.busy()) &&
        !state->gamePreparationStatus.loading() &&
        (editorBypass || !unidentified || !state->tableIntegrationScan.busy());
    const bool split = table && (state->selectedGameProfileId.empty() || kiki::native::save_snapshots::supported(state->selectedGameProfileId)) &&
        !state->gamePreparationStatus.loading() &&
        std::wstring(step.label) == ui_text::runInVpx && selectedTableUsesKiki(state);
    const std::wstring face(label);
    if (state->vpxSplitVisible != split) {
        state->vpxSplitVisible = split;
        InvalidateRect(GetDlgItem(state->window, IdSimplePlay), nullptr, FALSE);
    }
    SetWindowTextW(GetDlgItem(state->window, IdSimplePlay), face.c_str());
    EnableWindow(GetDlgItem(state->window, IdSimplePlay), enabled);
    state->workspaceWindows.setRunInVpxAction(face.c_str(), enabled);
    if (!table || (!state->vpxActionPulseGame.empty() &&
                   !samePath(table->directory, state->vpxActionPulseGame))) {
        state->vpxActionPulseStarted = 0;
        KillTimer(state->window, kVpxNextStepTimer);
    }
    if (enabled && table && !state->vpxActionPulsePending.empty() &&
        samePath(table->directory, state->vpxActionPulsePending)) {
        state->vpxActionPulsePending.clear();
        BOOL animate = TRUE;
        SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animate, 0);
        if (animate && !highContrastEnabled()) {
            state->vpxActionPulseStarted = GetTickCount64();
            state->vpxActionPulseGame = table->directory;
            SetTimer(state->window, kVpxNextStepTimer, 50, nullptr);
        }
    }
}

void highlightVpxNextStep(AppState *state) {
    if (const auto *table = selectedSimpleTable(state)) {
        state->vpxActionPulsePending = table->directory;
        refreshRunInVpxAction(state);
    }
}

void handleGameCommand(AppState *state, int id, WPARAM wParam) {
    HWND window = state->window;
    if (id == IdSimpleMoreInfo) {
        state->workbench.showInstallationInfo = !state->workbench.showInstallationInfo;
        std::wstring error;
        if (!kiki::native::workbench::saveSettings(state->paths,state->workbench,&error)) {
            state->workbench.showInstallationInfo = !state->workbench.showInstallationInfo;
            appendStatus(state,L"Could not save the information preference: "+error);
        }
        showLaunchpad(state);
    } else if (id == IdSimpleGallerySmaller || id == IdSimpleGalleryFit || id == IdSimpleGalleryLarger) {
        resizeGalleryCards(state, id == IdSimpleGalleryFit ? 0 : id == IdSimpleGalleryLarger ? 1 : -1);
    } else if (id == IdSimpleTableList &&
               HIWORD(wParam) == LBN_SELCHANGE) {
        if (state->libraryRefresh.busy())
            if (const auto *table = selectedSimpleTable(state))
                state->libraryRefreshSelection = table->directory;
        refreshSimpleSelection(state);
    } else if (id == IdSimpleRefreshGame) {
        refreshSelectedGameTables(state);
    } else if (id == IdSimpleTableFileBrowse) {
        if (chooseTableFileForSelected(state))
            refreshSimpleSelection(state);
    } else if (id == IdSimpleRomRootBrowse) {
        if (chooseRomRootForSelected(state)) {
            refreshSimpleSelection(state);
        }
    } else if (id == IdSimplePlay) {
        POINT cursor{};
        HWND button = GetDlgItem(window, IdSimplePlay);
        if (state->vpxSplitVisible && GetCursorPos(&cursor) && vpxSplitArrowHit(button, cursor))
            showVpxRuntimeMenu(state, button);
        else
            runInVpxAction(state);
    } else if (id == IdSimpleEditorLaunch) {
        state->workbench.vpxEditorLaunch = !state->workbench.vpxEditorLaunch;
        std::wstring error;
        if (!kiki::native::workbench::saveSettings(state->paths,
                                                   state->workbench, &error)) {
            state->workbench.vpxEditorLaunch =
                !state->workbench.vpxEditorLaunch;
            appendStatus(state, L"The launch mode was not saved: " + error);
        } else {
            appendStatus(state, state->workbench.vpxEditorLaunch
                ? L"Tables will open in the VPX editor. Press F5 in VPX to "
                  L"play; the D debug window and the Live Editor are available."
                : L"Tables will launch straight into play.");
        }
        InvalidateRect(GetDlgItem(window, IdSimpleEditorLaunch), nullptr, TRUE);
        refreshRunInVpxAction(state);
    } else if (id == IdSimpleRunRom) {
        const auto requestedAt = GetTickCount64();
        if (cancelSystemStart(state)) return;
        if (!state->setupReady() && !state->runtime->running() && selectedTableUsesKiki(state)) {
            runGuidedSetup(state);
            return;
        }
        if (!state->runtime->running() && !selectedTableAvailability(state, selectedSimpleTable(state))) return;
        if (!selectedTableUsesKiki(state)) { findSelectedPinMameRom(state); return; }
        using kiki::native::game_readiness::RomPrimaryAction;
        switch (kiki::native::game_readiness::romPrimaryAction(
            state->runtime->running(), selectedRomReady(state))) {
            case RomPrimaryAction::SetUp:
                setupSelectedRom(state);
                break;
            case RomPrimaryAction::Run:
                runSelectedRomForTinkering(state, requestedAt);
                break;
            case RomPrimaryAction::Stop:
                stopRuntime(state);
                break;
        }
    } else if (id == IdSimpleLogIn) {
        logInActivePlayer(state);
    } else if (id == IdSimplePalette) {
        state->openToolkitOnDisplay = false;
        state->workspaceWindows.togglePalette();
        syncToolkitToggle(state);
        usePollTimerIntervalAppropriateForVisibleWork(state);
    } else if (id == IdSimpleSecondScreen) {
        state->workspaceWindows.toggleSecondScreen();
        syncSecondScreenToggle(state);
        usePollTimerIntervalAppropriateForVisibleWork(state);
    } else if ((id == IdSimpleRomMode && HIWORD(wParam) == CBN_SELCHANGE) ||
               ((id == IdSimpleRomWidth || id == IdSimpleRomHeight) && HIWORD(wParam) == EN_KILLFOCUS)) {
        saveSimpleRomOptions(state);
    } else if (id == IdSimpleTableSetup) {
        showMachineSetup(state);
    } else if (id == IdSimpleOpenVpx) {
        const std::wstring executable = findVpxExecutable(state);
        if (executable.empty()) {
            kiki::native::notice::show(window,
                L"Choose your Visual Pinball installation in Guided Setup first.",
                L"Visual Pinball is not selected", MB_OK | MB_ICONINFORMATION);
            return;
        }
        const auto result = ShellExecuteW(window, L"open", executable.c_str(),
            nullptr, fs::path(executable).parent_path().c_str(), SW_SHOWNORMAL);
        if (reinterpret_cast<INT_PTR>(result) <= 32)
            kiki::native::notice::show(window,
                (L"Windows could not open Visual Pinball:\r\n\r\n" + executable).c_str(),
                L"Visual Pinball did not open", MB_OK | MB_ICONERROR);
    } else if (id == IdSimpleVpxBrowse) {
        const std::wstring current = findVpxExecutable(state);
        if (!current.empty() &&
            !vpxSupportReady(current)) {
            state->guidedSetupActive = true;
            updateVisualPinball(state, true);
            return;
        }
        const std::wstring path = choosePath(
            window, false,
            L"Choose VPinballX_BGFX64.exe (not a .vpx table)",
            vpxExecutablePicker(kiki::native::nearby::folder(
                {current,
                 kiki::native::directoryOf(
                     state->setupSelections.selectedTablesDirectory)})));
        if (!path.empty()) {
            if (confirmVpxExecutableUsable(state, path)) {
                std::wstring saveError;
                if (!rememberSelectedVpxExecutable(
                        state, path, &saveError)) {
                    kiki::native::notice::show(window, saveError.c_str(),
                                L"VPX setting was not saved",
                                MB_OK | MB_ICONERROR);
                    return;
                }
                refreshVpxStatus(state);
                refreshSimpleSelection(state);
                state->guidedSetupActive = true;
                updateVisualPinball(state, true);
            }
        }
    }
}

}  // namespace kiki::gadget_app
