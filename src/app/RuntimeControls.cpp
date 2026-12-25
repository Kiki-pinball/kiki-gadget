#include "TableActions.h"
#include "UiStageTiming.h"
#include "modules/runtime/host/SystemRetirement.h"
#include "modules/runtime/host/SystemSession.h"
#include "KikiGadgetOperations.h"
#include "GameUpdates.h"
#include "modules/runtime/packages/SystemTableSetup.h"
#include "modules/runtime/packages/NativeGamePackage.h"
#include "modules/runtime/packages/SystemDelivery.h"
#include "modules/runtime/packages/NativeLaunchComponents.h"

#include "modules/launchpad/notes/GameNotes.h"
#include "modules/launchpad/artwork/DndTopperArtwork.h"
#include "modules/game_library/node_lcd_bank/NodeLcdBank.h"
#include "modules/vpx/saves/SaveSnapshots.h"
#include "modules/runtime/launch/RomSnapshotIdentity.h"
#include "modules/runtime/loading/RuntimeSelectionResolver.h"

namespace kiki::gadget_app {

void setRunningUi(AppState *state, bool running) {
    EnableWindow(GetDlgItem(state->window, IdStart), !running);
    EnableWindow(GetDlgItem(state->window, IdStop), running);
    EnableWindow(GetDlgItem(state->window, IdSwitchTap), running);
    EnableWindow(GetDlgItem(state->window, IdSwitchClose), running);
    EnableWindow(GetDlgItem(state->window, IdSwitchOpen), running);
    EnableWindow(GetDlgItem(state->window, IdQuickStart), running);
    EnableWindow(GetDlgItem(state->window, IdQuickCoin), running);
    EnableWindow(GetDlgItem(state->window, IdQuickService), running);
    EnableWindow(GetDlgItem(state->window, IdQuickBack), running);
    EnableWindow(GetDlgItem(state->window, IdQuickLeftFlipper), running);
    EnableWindow(GetDlgItem(state->window, IdQuickRightFlipper), running);
    HWND run = GetDlgItem(state->window, IdSimplePlay);
    HWND runRom = GetDlgItem(state->window, IdSimpleRunRom);
    refreshRunInVpxAction(state);
    SetWindowTextW(runRom, running ? L"Stop ROM" :
                   selectedRomReady(state) ? L"Run ROM" : L"Set up ROM");
    // Launching a table stops the local ROM runtime itself, so a running
    // runtime never disables the VPX play action.

    refreshRomAction(state);
    InvalidateRect(run, nullptr, TRUE);
    InvalidateRect(runRom, nullptr, TRUE);
    for (int id : {IdSimpleAddGameCard, IdSimpleTablesBrowse,
                   IdSimpleRefresh, IdSimpleRefreshGame,
                   IdSimpleTableFileBrowse, IdSimpleRomRootBrowse,
                   IdSimpleRuntimeOptions,
                   IdSimpleRuntimeBrowse, IdSimpleVpxBrowse})
        EnableWindow(GetDlgItem(state->window, id), !running);
    refreshDebugLogsControl(state, selectedSimpleTable(state));
}

void syncToolkitToggle(AppState *state) {
    if (!state) return;
    const bool visible = state->workspaceWindows.paletteVisible();
    if (visible == state->toolkitVisible) return;
    state->toolkitVisible = visible;
    HWND button = GetDlgItem(state->window, IdSimplePalette);
    SetWindowTextW(button, visible ? L"Hide Toolkit" : L"Toolkit");
    InvalidateRect(button, nullptr, FALSE);
}

/* Run ROM owns one dock slot. A loaded topper can change its action
 * without changing window visibility, e.g. Venom's screen-only mode. */
void syncSecondScreenToggle(AppState *state) {
    if (!state) return;
    const bool available = state->workspaceWindows.secondScreenAvailable();
    const bool on = available && state->workspaceWindows.secondScreenVisible();
    const auto action = available ? state->workspaceWindows.secondScreenAction() : L"2nd Screen: Off";
    if (available == state->secondScreenAvailable &&
        on == state->secondScreenOn && action == state->secondScreenAction)
        return;
    const bool availabilityChanged = available != state->secondScreenAvailable;
    state->secondScreenAvailable = available;
    state->secondScreenOn = on;
    HWND button = GetDlgItem(state->window, IdSimpleSecondScreen);
    state->secondScreenAction = action;
    SetWindowTextW(button, action);
    SetWindowLongPtrW(button, GWLP_USERDATA, on ? 1 : 0);
    InvalidateRect(button, nullptr, FALSE);
    if (availabilityChanged) showLaunchpad(state); // Also lays out the changed controls.
}


/* Refresh the controls once the worker is queued so cancellation is live. */
void pollStartingRuntime(AppState *state) {
    native::UiStageTiming timing(&state->log, &state->settings);
    refreshRomAction(state);
    usePollTimerInterval(state, 50);
    timing.mark(L"refresh-rom-action");
}

bool cancelSystemStart(AppState *state) {
    if (!state || !state->romStart.busy() || !state->romStartAbort || state->romStartAbort->load()) return false;
    state->romStartAbort->store(true);
    state->workspaceWindows.endRomSession();
    // The completion then closes the start quietly instead of reporting a failure.
    state->stopAfterRomStart = true;
    appendStatus(state, L"Cancelling the game start...");
    refreshRomAction(state);
    return true;
}

void startSystemRuntime(AppState *state, const std::wstring &title, const std::wstring &tableFile, ULONGLONG requestedAt) {
    if (!state || state->runtime->stopPending() || state->runtime->running() || state->romStart.busy() ||
        state->vpxSaveSnapshot.busy() || state->vpxLaunchPreparation.busy()) return;
    if (refuseLaunchForSystemGame(state)) return;
    const auto paintedAt = beginRomLoading(state, title, requestedAt);
    const auto plugin = std::filesystem::path(findVpxExecutable(state)).parent_path() / L"plugins/kiki";
    state->stopAfterRomStart = false;
    auto abort = std::make_shared<std::atomic<bool>>(false);
    state->romStartAbort = abort;
    // The worker resolves the current registration; a missing one throws.
    state->romStart.request([tableFile, plugin, data = state->paths.dataRoot,
                             requestedAt, paintedAt, debug = state->settings.debugLogs,
                             settings = state->settings, log = &state->log, abort](const auto &cancel) {
        AppState::RomStartResult result;
        result.launch = settings;
        result.systemModule = true;
        // Stop, Cancel and closing the window abandon the start at any step.
        const std::function<bool()> cancelled = [abort, &cancel] { return abort->load() || cancel.load(); };
        try {
            kiki::native::SystemLaunch game;
            kiki::table_actions::systemLaunch(data, plugin, tableFile, game, cancelled);
            if (debug) {
                game.requestedAt = requestedAt;
                game.windowPaintedAt = paintedAt;
            }
            game.cancelled = cancelled;
            result.launch.profileId = game.profile;
            auto host = std::make_unique<kiki::native::RuntimeHost>();
            if (host->startSystem(game, log, &result.error)) result.runtime = std::move(host);
            // Readiness can win the last poll against a cancel: a started machine is
            // still given up here, and it stops on its own thread.
            if (result.runtime && cancelled()) {
                result.runtime->stop();
                result.runtime.reset();
                result.error = L"The game start was cancelled.";
            }
        } catch (const std::exception &error) { result.error = kiki::native::wide(error.what()); }
        return result;
    });
    pollStartingRuntime(state);
    if (!state->displayOnly) state->workspaceWindows.showPalette();
}

void startRuntime(AppState *state, ULONGLONG requestedAt) {
    if (!state || state->runtime->stopPending() || state->runtime->running() || (state->romStart.busy() || (state->vpxSaveSnapshot.busy() || state->vpxLaunchPreparation.busy()))) return;
    // The same gate as every launch, also when a deferred setup step calls back here.
    if (refuseLaunchForSystemGame(state)) return;
    readSettingsFromControls(state);
    std::wstring bankTable;
    if (kiki::native::node_lcd_bank::supports(state->settings.profileId)) {
        const auto *table = selectedSimpleTable(state);
        if (table && selectedTableProfileId(state, *table) == state->settings.profileId)
            bankTable = selectedTableFile(state, *table);
    }
    if (!prepareNodeLcdBank(state, state->settings.profileId, bankTable, NodeLcdSetup::RunRom, [state, requestedAt] {
        startRuntime(state, requestedAt);
    })) return;
    kiki::native::RuntimeProbe setProbe;
    if (!ensureRomSetForLaunch(state, state->settings.sysrootPath, &setProbe)) return;
    appendStatus(state, L"Starting " + state->settings.profileId + L"...");
    if (!state->romLoading.active()) beginRomLoading(state, state->settings.profileId);
    const auto paths = state->paths;
    const auto settings = state->settings;
    const auto locations = state->setupSelections;
    state->stopAfterRomStart = false;
    state->romStartAbort.reset();
    auto *log = &state->log;
    const auto queuedAt = GetTickCount64();
    state->romStart.request([paths, settings, locations, log,
                             setProbe, requestedAt, queuedAt](const auto &) {
        AppState::RomStartResult result;
        result.launch = settings;
        const auto checkRuntime = [&](const std::wstring &path) {
            if (setProbe.validatedFor(path)) return setProbe;
            return kiki::native::probeRuntime(paths, path, locations.selectedVpxExecutable);
        };
        if (_wcsicmp(settings.runtimePath.c_str(), locations.selectedRuntimeLibrary.c_str()) == 0) {
            const auto resolution = kiki::native::runtime_selection::resolveConfiguredRuntime(
                paths, locations, checkRuntime);
            result.probe = resolution.probe;
            result.launch.runtimePath = resolution.selectedPath;
        } else {
            result.probe = checkRuntime(settings.runtimePath);
        }
        if (!result.probe.ready) { result.error = result.probe.detail; return result; }
        if (kiki::native::save_snapshots::supported(settings.profileId) &&
            !kiki::native::save_snapshots::directLaunchAllowed(settings.statePath, &result.error)) return result;
        if (!kiki::native::saveLaunchSettings(paths, result.launch, &result.error)) {
            result.error = L"Configuration save failed: " + result.error;
            return result;
        }
        const auto player = kiki::native::ic::activePlayerIdentity(paths);
        auto runtime = std::make_unique<RuntimeHost>();
        if (runtime->start(paths, result.launch, log, &result.error,
                player.uuid, player.name, player.avatar, player.color,
                {requestedAt, queuedAt, result.probe}))
            result.runtime = std::move(runtime);
        return result;
    });
    // Present SPIKE's first frame before creating the optional Toolkit.
    state->openToolkitOnDisplay = !state->displayOnly && state->workbench.autoOpenToolkit &&
        !state->workspaceWindows.paletteVisible();
    state->workspaceWindows.beginRomSession(requestedAt);
    pollStartingRuntime(state);
}

// The host owns the state lease, DLL, callbacks and run environment. Transfer
// them together and keep the launch gate closed until destruction finishes.
static void retireRom(std::unique_ptr<RuntimeHost> runtime) {
    kiki::native::system_retirement::retireWork(
        [host = std::shared_ptr<RuntimeHost>(std::move(runtime))]() mutable {
            host->stop();
            while (host->stopPending()) {
                Sleep(50);
                host->stop();
            }
            const bool failed = host->stopFailed();
            host.reset();
            return failed ? std::wstring(L"Check the runtime shutdown log.") : std::wstring{};
        }, true);
}

void finishRuntimeStart(AppState *state) {
    std::unique_ptr<AppState::RomStartResult> result;
    try { result = state->romStart.take(); }
    catch (...) {
        result = std::make_unique<AppState::RomStartResult>();
        result->error = L"ROM startup failed unexpectedly.";
    }
    if (!result) return;
    state->romStartAbort.reset();
    if (state->closeAfterRomStart || state->stopAfterRomStart) {
        if (result->runtime && !result->systemModule)
            retireRom(std::move(result->runtime));
        result.reset();
        state->systemStopping = kiki::native::system_retirement::pending() != 0;
        finishRomLoading(state);
        state->workspaceWindows.closeAll();
        setRunningUi(state, false);
        if (state->closeAfterRomStart) PostMessageW(state->window, WM_CLOSE, 0, 0);
        return;
    }
    if (!result->systemModule) state->probe = result->probe;
    const auto &error = result->error;
    if (!result->runtime) {
        state->workspaceWindows.closeAll();
        finishRomLoading(state);
        appendStatus(state, L"Start failed: " + error);
        using kiki::native::runtime_failure_guidance::Category;
        switch (kiki::native::runtime_failure_guidance::
                    categorizeRuntimeStartFailure(error)) {
        case Category::HostGraphicsBackend:
            offerRuntimeInstallationRecovery(state, error);
            break;
        case Category::UnsupportedMachineProfile:
            kiki::native::notice::show(
                state->window,
                (L"The configured runtime installation is valid, but it does not support the selected game's exact profile or executable. Changing the runtime location will not help. Check for a runtime update or verify that the ROM matches the selected release.\r\n\r\nRuntime:\r\n" +
                 state->probe.path + L"\r\n\r\nReason:\r\n" + error).c_str(),
                L"This game is not supported by the current runtime",
                MB_OK | MB_ICONWARNING);
            break;
        case Category::IncompleteGuestExtraction:
            kiki::native::notice::show(
                state->window,
                (L"A required system file is missing from the game. Check the selected ROM or install a complete ROM set from the matching image.\r\n\r\nGame root:\r\n" +
                 state->settings.sysrootPath + L"\r\n\r\nReason:\r\n" + error).c_str(),
                L"The selected ROM is incomplete", MB_OK | MB_ICONWARNING);
            break;
        case Category::Other:
            kiki::native::notice::show(state->window, error.c_str(),
                        L"Kiki could not start the game",
                        MB_OK | MB_ICONERROR);
            break;
        }
        setRunningUi(state, false);
        return;
    }
    if (!result->systemModule &&
        _wcsicmp(result->probe.path.c_str(), state->setupSelections.selectedRuntimeLibrary.c_str()) != 0) {
        std::wstring saveError;
        if (!rememberSelectedRuntimeLibrary(state, result->probe.path, &saveError))
            appendStatus(state, L"Runtime selection was not saved: " + saveError);
    }
    state->runtime = std::move(result->runtime);
    state->workspaceWindows.setRuntime(state->runtime.get());
    if (state->displayOnly) ShowWindow(state->window, SW_HIDE);
    state->wasRunning = true;
    usePollTimerInterval(state, 16);
    setRunningUi(state, true);
    // Mark the freshly loaded snapshot, not the previous player's cached data.
    state->pendingAudioStatus = !result->systemModule && state->runtime->audioStarting();
    if (result->systemModule || state->pendingAudioStatus)
        appendStatus(state, L"Runtime started.");
    else appendStatus(state, state->runtime->audioReady()
        ? L"Runtime started. Audio is active." : L"Runtime started without audio.");
    // Some machines look broken while they boot; say so before the
    // player wonders whether the ROM failed.
    if (!result->systemModule) notifyGameLaunch(state, state->settings.profileId);
    // A late registration or an offline library scan may have missed the
    // photos. Only recheck the launched game. The live display picks up
    // the finished pack without restarting the ROM.
    if (state->runtime->hasFittedTopper() &&
        kiki::native::artwork::needsDndTopperPhotos(state->runtime->profileId())) {
        if (const auto *table = selectedSimpleTable(state))
            downloadEnabledTopperArtwork(state, table);
    }
    if (state->runForMilliseconds)
        SetTimer(state->window, kQualificationStopTimer,
                 state->runForMilliseconds, nullptr);
}

void stopRuntime(AppState *state) {
    if (!state) return;
    if ((state->romStart.busy() || (state->vpxSaveSnapshot.busy() || state->vpxLaunchPreparation.busy()))) {
        state->stopAfterRomStart = true;
        state->workspaceWindows.endRomSession();
        cancelSystemStart(state);
        return;
    }
    finishRomLoading(state);
    state->workspaceWindows.releaseSwitches();
    if (!state->tappedSwitch.empty()) {
        std::wstring ignored;
        state->runtime->setSwitch(state->tappedSwitch, false, &ignored);
        state->tappedSwitch.clear();
    }
    state->pendingAudioStatus = false;
    state->wasRunning = false;
    // Release every window and its display target before handing off the host.
    state->workspaceWindows.closeAll();
    if (state->runtime->hostsSpike()) {
        auto previous = std::move(state->runtime);
        state->runtime = std::make_unique<RuntimeHost>();
        state->workspaceWindows.setRuntime(state->runtime.get());
        retireRom(std::move(previous));
    } else {
        state->runtime->stop();
    }
    state->systemStopping = state->runtime->stopPending() || kiki::native::system_retirement::pending();
    usePollTimerIntervalAppropriateForVisibleWork(state);
    syncToolkitToggle(state);
    syncSecondScreenToggle(state);
    setRunningUi(state, false);
    if (state->systemStopping) {
        appendStatus(state, L"Waiting for the game to finish stopping.");
    } else if (state->runtime->stopFailed()) {
        state->teardownFailed = true;
        appendStatus(state, L"The game did not shut down cleanly. Check the runtime log.");
    } else appendStatus(state, L"Runtime stopped.");
}

void tapSwitch(AppState *state) {
    const std::wstring id = controlText(state->window, IdSwitch);
    if (id.empty()) {
        appendStatus(state, L"Enter a switch manual ID, such as C9.");
        return;
    }
    if (!state->tappedSwitch.empty()) {
        std::wstring releaseError;
        state->runtime->setSwitch(state->tappedSwitch, false, &releaseError);
        state->tappedSwitch.clear();
    }
    std::wstring error;
    if (!state->runtime->setSwitch(id, true, &error)) {
        appendStatus(state, L"Switch " + id + L" failed: " + error);
        return;
    }
    state->tappedSwitch = id;
    SetTimer(state->window, kTapTimer, 80, nullptr);
    appendStatus(state, L"Switch " + id + L" tapped.");
}

void tapKnownSwitch(AppState *state, const wchar_t *manualId) {
    setControlText(state->window, IdSwitch, manualId);
    tapSwitch(state);
}

void tapQuickSwitch(AppState *state,
                    kiki::native::quick_switch::Action action) {
    std::vector<kiki::native::RuntimeSwitchState> states;
    std::wstring error;
    if (!state->runtime->switchStates(&states, &error)) {
        appendStatus(state, L"Could not read the switch inventory: " + error);
        return;
    }
    std::vector<kiki::native::quick_switch::Candidate> candidates;
    candidates.reserve(states.size());
    for (const auto &entry : states)
        candidates.push_back({entry.manualId, entry.name});
    const auto match = kiki::native::quick_switch::resolve(action, candidates);
    if (!match) {
        appendStatus(
            state,
            std::wstring(L"Could not identify the ordinary ") +
                kiki::native::quick_switch::actionName(action) +
                L" switch from this game's inventory. No switch was sent.");
        return;
    }
    tapKnownSwitch(state, match->manualId.c_str());
}

}  // namespace kiki::gadget_app
