#include "LaunchpadStyle.h"
#include "modules/runtime/sessions/advanced/AdvancedSession.h"
#include "UiStageTiming.h"
#include "EditionUpdate.h"
#include "modules/vpx/setup/VpxSetup.h"
#include "modules/playtest/ScenarioCatalog.h"
#include "modules/launchpad/dashboard/VpxNextStep.h"
#include "vps/VpsPlays.h"
#include "modules/runtime/host/SystemRetirement.h"
#include <thread>
#include "../modules/game_import/game_download_window/GameDownloadWindow.h"

namespace kiki::gadget_app {
namespace {
// How long closing waits for a game that is still stopping.
constexpr ULONGLONG kSystemStopDeadlineMs = 60000;
}

void ensureLibraryViewsInitialized(AppState *state) {
    if (state->libraryViewsInitialized) return;
    state->libraryViewsInitialized = true;
    HWND window = state->window;
    {
        auto selectViewerPlayer = [state](const std::string &uuid) {
            state->workbench.viewerPlayerUuid = uuid;
            std::wstring error;
            if (!kiki::native::workbench::saveSettings(state->paths, state->workbench, &error))
                appendStatus(state, L"Player selection could not be saved: " + error);
        };
        std::wstring achievementsError;
        auto playerContext = [state, selectViewerPlayer] {
            return captureLibraryContext(state, selectViewerPlayer);
        };
        state->achievements.setContextLoader(playerContext);
        state->achievements.setPlayerKeys([state] {
            auto keys = state->workbench.inputBindings;
            keys[0].keyboard = state->workbench.loginHotkey;
            return keys;
        }, [state](size_t slot, const native::bindings::Assignment &binding) -> std::wstring {
            if (slot >= 4) return L"Choose a player key from 1 to 4.";
            auto next = state->workbench;
            auto &target = next.inputBindings[slot];
            target.playerId = binding.playerId;
            target.gamepad = binding.gamepad;
            if (!slot) next.loginHotkey = binding.keyboard;
            else target.keyboard = binding.keyboard;
            std::wstring error;
            if (!native::workbench::saveSettings(state->paths, next, &error))
                return error.empty() ? L"Could not save the player key." : error;
            state->workbench.inputBindings[slot] = target;
            if (!slot) state->workbench.loginHotkey = next.loginHotkey;
            return {};
        });
        state->achievements.setCabinetHost([state] {
            return state->probe.ready ? state->probe.path : state->setupSelections.selectedRuntimeLibrary;
        }, [state](const std::string& uuid) -> std::wstring {
            native::advanced_session::Session session(state->runtime.get(), &state->remoteSession);
            std::wstring error;
            if (!session.queueQrScan(uuid, &error))
                return error.empty() ? L"Start a game with local IC enabled." : error;
            return L"Scan sent. Check the game for login.";
        });
        state->achievements.setPlayerAction([state](auto action, const std::string &uuid) {
            using Action = native::ic_player_window::PlayerAction;
            const bool editor = action == Action::Add || action == Action::Edit;
            if (editor) state->log.write(action == Action::Add ? L"[ic] Add player requested" : L"[ic] Edit player requested");
            auto result = state->workspaceWindows.actOnPlayer(action, uuid);
            if (editor) state->log.write(result.empty() ? L"[ic] Player editor opened" : L"[ic] Player editor request deferred or failed");
            return result;
        });
        state->achievements.setArtworkAction([state](const std::string &family,
                                                     const std::wstring &title) {
            requestSternBadges(state, family, title);
        });
        if (!state->achievements.initialize(
                GetModuleHandleW(nullptr), window,
                kiki::native::joinPath(state->paths.configDirectory, L"achievement-library"),
                &state->selectedGameStatePath, &state->selectedGameProfileId,
                &achievementsError, state->paths.dataRoot))
            appendStatus(state, achievementsError);
        applyLibraryPalette(state);
        layoutControls(state);
        showLaunchpad(state);
    }
}

void createMainWindow(AppState *state) {
    HWND window = state->window;
    logStartupStage(state, L"main window created");
    applyWindowChrome(state);
    createControls(state);
    logStartupStage(state, L"controls created");
    {
        std::wstring recoveryError;
        if (!kiki::native::managed_vpx::recoverInterruptedSidecarLease(
                state->paths, &recoveryError))
            appendStatus(state, recoveryError);
    }
    native::vpxsetup::cleanDeferredFiles(findVpxExecutable(state), state->paths.configFile);
    const bool prepared = recoverPreparedUpdate(state);
    // An interrupted update of the edition's own source comes before anything else.
    const auto interrupted = kiki::edition_update::available()
        ? kiki::edition_update::interrupted({state->paths.dataRoot, state->paths.executable, findVpxExecutable(state), {},
              [state](const std::wstring &text) { state->log.write(L"[edition-update] " + text); }})
        : kiki::edition_update::Interrupted{};
    if (interrupted.probeInstalledRuntime) {
        // Regular startup checks presence only. Finish the deferred load check
        // here while the matched update record still identifies this VPX.
        adoptInstalledVpxRuntime(state, findVpxExecutable(state));
        state->log.write(L"[edition-update] post-restart runtime probe: " + state->probe.detail);
    }
    if (interrupted.unfinished) {
        state->log.write(L"[edition-update] " + interrupted.detail);
        setUpdateUi(state, UpdateUiState::Available, interrupted.detail);
    } else if (!prepared) {
        setUpdateUi(
            state,
            state->workbench.updateFeed.empty()
                ? UpdateUiState::NotConfigured
                : UpdateUiState::Idle,
            state->workbench.updateFeed.empty()
                ? L"No signed update source is configured."
                : L"Choose Check for Updates to compare this installation with the signed feed.");
    }
    {
        std::wstring workspaceError;
        if (!state->workspaceWindows.initialize(
                GetModuleHandleW(nullptr), window, &state->paths,
                &state->workbench, &state->settings,
                &state->selectedGameStatePath,
                &state->selectedGameProfileId, state->runtime.get(),
                &state->remoteSession, &state->log,
                &workspaceError))
            appendStatus(state, workspaceError);
        state->workspaceWindows.setAvatarDownload([state](HWND owner, std::function<void()> refresh) {
            state->log.write(L"[ic] Avatar gallery requested");
            requestSternAvatars(state, owner, std::move(refresh));
        });
        state->workspaceWindows.setPlaytestGameActions(
            [state](const kiki::native::playtest::Scenario &scenario, std::wstring *error) {
                if (state->runtime->running() || state->remoteSession.running() ||
                    state->romStart.busy() || state->managedVpxProcess || state->vpxLoading) {
                    *error = L"Close the current ROM or VPX session before selecting another game for a playtest.";
                    return false;
                }
                const auto matches = [&](const auto &table) {
                    return table.integration == TableIntegration::Kiki &&
                        kiki::native::playtest::isCompatible(scenario, selectedTableProfileId(state, table));
                };
                if (const auto *selected = selectedSimpleTable(state); selected && matches(*selected))
                    return true;
                if (!scenario.profiles.empty())
                    for (const auto &table : state->tables)
                        if (matches(table)) {
                            const auto directory = table.directory;
                            return selectTableDirectory(state, directory);
                        }
                *error = L"No installed game matches this playtest's game and software version. Add the matching ROM to the library first.";
                return false;
            },
            [state] { runSelectedRomForTinkering(state); },
            [state] { return state->romLoading.active() || state->romStart.busy() || state->gamePreparationStatus.loading() ||
                state->artworkRunning.load() || state->nodeLcdRunning.load(); });
    }
    usePollTimerInterval(state, 1000);
    startInputMonitoring(state);
    SetTimer(state->window, kInputPollTimer, 20, nullptr);
    appendStatus(state, L"Player data: " + state->paths.dataRoot);
    appendStatus(state, state->probe.detail);
    logStartupStage(state, L"views initialised");
    showLaunchpad(state);
}

void serviceMainWindowTimer(AppState *state, WPARAM wParam) {
    HWND window = state->window;
    // The close watchdog runs whatever else is still loading.
    if (wParam == kCloseWatchdogTimer) {
        serviceCloseWatchdog(state);
        return;
    }
    if (state->startupLoading) {
        if (state->startupLibraryLoad.ready() || !state->startupLibraryError.empty())
            finishStartupLibrary(state);
        return;
    }
    if (wParam == kVpxNextStepTimer) {
        HWND button = GetDlgItem(window, IdSimplePlay);
        if (!state->vpxActionPulseStarted ||
            GetTickCount64() - state->vpxActionPulseStarted >= kiki::native::vpx_next_step::pulseDuration ||
            !IsWindowVisible(button) || !IsWindowEnabled(button) || IsIconic(window) || highContrastEnabled()) {
            state->vpxActionPulseStarted = 0;
            KillTimer(window, kVpxNextStepTimer);
        }
        if (button) InvalidateRect(button, nullptr, FALSE);
        return;
    }
    if (wParam == kGuidedSetupGlowTimer) {
        HWND button = GetDlgItem(window, IdSimpleGuidedSetup);
        if (IsWindowVisible(button) && !IsIconic(window) &&
            !highContrastEnabled() && !state->vpxSetupRunning.load()) {
            RECT aura{};
            GetWindowRect(button, &aura);
            MapWindowPoints(nullptr, window, reinterpret_cast<POINT *>(&aura), 2);
            InflateRect(&aura, dpiPixels(state->dpi, 24), dpiPixels(state->dpi, 24));
            // Animate the surrounding shell, not the owner-drawn button.
            // Keeping the button out of the repaint avoids its GDI clear/draw flicker.
            InvalidateRect(window, &aura, FALSE);
        }
        return;
    }
    if (wParam == kInputPollTimer) {
        bool needed = kiki::native::bindings::capturing();
        for (const auto &binding : state->workbench.inputBindings)
            needed = needed || !binding.gamepad.empty();
        if (needed) state->inputMonitor.pollControllers(
            [state](auto input) { handleBindingInput(state, input); });
        return;
    }
    if (wParam == kPollTimer) {
        if (state->storageMove.busy()) { finishStorageMove(state); return; }
        native::UiStageTiming timing(&state->log, &state->settings);
        finishRuntimeStart(state);
        timing.mark(L"finish-runtime-start");
        // Service the player's display before library, account and update work.
        if (state->runtime->pollPrimaryDisplay())
            state->workspaceWindows.presentPrimary();
        if (state->dashboardArtwork.service()) {
            InvalidateRect(GetDlgItem(window, IdSimpleTableList), nullptr, FALSE);
            InvalidateRect(GetDlgItem(window, IdSimpleAddGameCard), nullptr, FALSE);
        }
        timing.mark(L"primary-display-and-artwork");
        finishVpxStatusRefresh(state);
        finishLibraryRefresh(state);
        finishTableFolderSync(state);
        finishSelectedGameTableRefresh(state);
        timing.mark(L"library-refresh");
        finishSelectedGamePreparation(state);
        timing.mark(L"selection-and-launch");
        finishSelectedTableAvailability(state);
        finishTableIntegrationScan(state);
        timing.mark(L"table-availability");
        serviceAvailableUpdates(state);
        if (state->updateCleanupAt && GetTickCount64() >= state->updateCleanupAt &&
            !state->updateWorkRunning.load()) {
            state->updateCleanupAt = 0;
            cleanupFinishedUpdates(state);
        }
        serviceTableLoading(state);
        timing.mark(L"updates-and-table-loading");
        // Machines stopping in the background: show it, run a launch queued
        // behind them, and close once they are done or the close deadline passed.
        if (state->runtime->stopPending()) {
            state->runtime->stop();
            if (state->runtime->stopFailed() && !state->teardownFailed) {
                state->teardownFailed = true;
                appendStatus(state, L"The game did not shut down cleanly. Check the runtime log.");
            }
        }
        const auto retiring = kiki::native::system_retirement::snapshot();
        const bool stopping = state->runtime->stopPending() || retiring.pending != 0;
        if (stopping != state->systemStopping) {
            if (!stopping && !retiring.failures && !state->teardownFailed)
                appendStatus(state, L"Runtime stopped.");
            state->systemStopping = stopping;
            refreshRomAction(state);
            if (!stopping && state->closeAfterSystemStop) {
                state->closeAfterSystemStop = false;
                PostMessageW(state->window, WM_CLOSE, 0, 0);
            }
        }
        for (const auto &failure : kiki::native::system_retirement::takeFailures()) {
            state->log.write(L"[system] " + failure);
            appendStatus(state, L"The game did not shut down cleanly: " + failure);
            state->teardownFailed = true;
        }
        if (state->managedVpxProcess &&
            WaitForSingleObject(state->managedVpxProcess, 0) ==
                WAIT_OBJECT_0) {
            appendStatus(state, L"VPX session ended.");
            vps_ui::completePlay(*state);
            finishManagedVpxSession(state);
        }
        if (state->wasRunning && !state->runtime->running()) {
            const std::wstring runtimeState = state->runtime->stateText();
            appendStatus(state, L"Runtime ended: " + runtimeState);
            stopRuntime(state);
        }
        if (state->pendingAudioStatus && !state->runtime->audioStarting()) {
            state->pendingAudioStatus = false;
            if (state->wasRunning) appendStatus(state, state->runtime->audioReady()
                ? L"Audio is active." : L"Audio is unavailable. The game can continue.");
        }
        serviceRomLoading(state);
        timing.mark(L"session-and-rom-loading");
        if (state->workspaceWindows.anyVisible()) {
            state->workspaceWindows.refresh();
            syncSecondScreenToggle(state);
        }
        timing.mark(L"workspace-refresh");
        // Closing the Toolkit itself can hide the last workspace window.
        syncToolkitToggle(state);
        syncLoginScanner(state);
        serviceLoginScanner(state);
        usePollTimerIntervalAppropriateForVisibleWork(state);
        vps_ui::offerReminders(*state);
        timing.mark(L"toolkit-and-login");
    } else if (wParam == kTapTimer) {
        KillTimer(window, kTapTimer);
        if (!state->tappedSwitch.empty()) {
            std::wstring error;
            if (!state->runtime->setSwitch(state->tappedSwitch, false,
                                          &error))
                appendStatus(state, L"Switch release failed: " + error);
            state->tappedSwitch.clear();
        }
    } else if (wParam == kQualificationStopTimer) {
        KillTimer(window, kQualificationStopTimer);
        appendStatus(state, L"Qualification interval completed.");
        stopRuntime(state);
        DestroyWindow(window);
    }
}

/* Past the close deadline something still holds the close up, most often a
 * game whose shutdown thread still owns its runtime library, which must not
 * be unloaded under it. Log, say so in the status text and end the process
 * deliberately, without library shutdown and without any dialog. */
void abandonStoppingGame(AppState *state) {
    state->log.write(L"[shutdown] closing did not finish within the deadline; ending Gadget");
    appendStatus(state, L"The game did not stop in time. Gadget is closing without waiting for it.");
    if (state->window) UpdateWindow(state->window);
    TerminateProcess(GetCurrentProcess(), 1);
}

namespace {
/* A last resort for a UI thread that is itself stuck past the deadline, so no
 * wait on the close path is unbounded. */
void startCloseBackstop(ULONGLONG deadline) {
    try {
        std::thread([deadline] {
            const auto now = GetTickCount64();
            Sleep(DWORD((deadline > now ? deadline - now : 0) + 10000));
            TerminateProcess(GetCurrentProcess(), 1);
        }).detach();
    } catch (...) {}
}
}  // namespace

/* Sets the one deadline of the whole close, once, when a close is accepted;
 * it covers startup cancellation, game shutdown and window destruction. */
void armCloseDeadline(AppState *state) {
    if (state->closeDeadline) return;
    state->closeDeadline = GetTickCount64() + kSystemStopDeadlineMs;
    SetTimer(state->window, kCloseWatchdogTimer, 500, nullptr);
    startCloseBackstop(state->closeDeadline);
    appendStatus(state, L"Closing...");
}

void serviceCloseWatchdog(AppState *state) {
    if (!state->closeDeadline || state->closeWatchdogFiring || GetTickCount64() < state->closeDeadline) return;
    state->closeWatchdogFiring = true;
    abandonStoppingGame(state);
}

void closeMainWindow(AppState *state) {
    HWND window = state->window;
    // Everything that can refuse or veto the close is asked first, before the
    // close is accepted and the watchdog armed. Once accepted, a repeated
    // WM_CLOSE from a deferred step skips these questions.
    if (!state->closeAccepted) {
        if (state->storageMove.busy()) return;
        if (state->extractionRunning.load()) {
            state->extractionCancel.store(true);
            const bool installing = state->extractionInstallsRomSet;
            kiki::native::notice::show(
                state->extractionProgress.handle(),
                installing
                    ? L"Kiki is cancelling the installation and removing its temporary files. The source remains unchanged."
                    : L"Kiki is cancelling the extraction and removing its temporary files. The source remains unchanged.",
                installing ? L"Cancelling installation" : L"Cancelling extraction",
                MB_OK | MB_ICONINFORMATION);
            return;
        }
        if (kiki::native::game_download_window::sternDownloadInProgress()) {
            kiki::native::notice::show(
                window,
                (std::wstring(L"A ROM download is running. Cancel it in the ") +
                 kiki::native::game_download_window::kWindowTitle +
                 L" window (the partial file is kept) or wait for it to finish before closing.").c_str(),
                L"Download in progress", MB_OK | MB_ICONINFORMATION);
            return;
        }
        if (state->updateWorkRunning.load()) {
            kiki::native::notice::show(window,
                        L"Kiki is checking or downloading an update. Please wait for it to finish before closing.",
                        L"Update in progress", MB_OK | MB_ICONINFORMATION);
            return;
        }
        if (state->vpxSetupRunning.load()) {
            kiki::native::notice::show(window,
                        L"Kiki is downloading or installing VPX support. Please wait for it to finish before closing.",
                        L"VPX setup in progress",
                        MB_OK | MB_ICONINFORMATION);
            return;
        }
        if (!state->achievements.confirmClose()) return;
        if (state->workspaceWindows.deferPlayfieldToolsClose()) return;
        // Accepted: from here the close always completes, at the latest at the
        // deadline, so nothing can cancel it and the watchdog is never disarmed.
        state->closeAccepted = true;
        armCloseDeadline(state);
        state->log.write(L"[shutdown] Closing Gadget");
        // The game gets its stop request first, before any wait on other workers,
        // so its whole shutdown fits within the deadline.
        if (state->romStart.busy()) {
            state->closeAfterRomStart = true;
            cancelSystemStart(state);
        } else {
            stopRuntime(state);
        }
    }
    if (state->vpxLaunchPreparation.busy()) {
        state->vpxLaunchPreparation.close();
        state->afterVpxLaunchPreparation = {};
        state->vpxLoadingProgress.close(false);
        return;
    }
    if (state->vpxSaveSnapshot.busy()) {
        state->closeAfterVpxSaveSnapshot = true;
        state->vpxLoadingProgress.close(false);
        return;
    }
    if (state->romStart.busy()) {
        state->closeAfterRomStart = true;
        cancelSystemStart(state);
        return;
    }
    if (state->startupLoading) {
        state->startupLibraryLoad.cancel();
        state->closeAfterStartup = true;
        return;
    }
    if (state->tableScriptRunning) {
        SetPropW(state->window, L"CloseAfterTableInspection", reinterpret_cast<HANDLE>(1));
        return;
    }
    if (state->artworkRunning.load()) {
        state->closeAfterArtwork = true;
        state->artworkCancel.store(true);
        return;
    }
    stopRuntime(state);
    // A game still shutting down finishes first. The window stays up with the
    // stopping state and closes after it, or the watchdog ends the process.
    if (state->runtime->stopPending() || kiki::native::system_retirement::pending()) {
        if (!state->closeAfterSystemStop) {
            state->closeAfterSystemStop = true;
            appendStatus(state, L"Gadget closes as soon as the game has stopped.");
        }
        state->systemStopping = true;
        refreshRomAction(state);
        usePollTimerInterval(state, 50);
        return;
    }
    state->workspaceWindows.closeAll();
    finishManagedVpxSession(state);
    state->remoteSession.stop();
    DestroyWindow(window);
    return;
}

void destroyMainWindow(AppState *state) {
    HWND window = state ? state->window : nullptr;
    if (state) {
        // Destruction joins workers; the close deadline and its backstop bound them.
        armCloseDeadline(state);
        state->vpxLaunchPreparation.stop();
        state->afterVpxLaunchPreparation = {};
        state->vpxSaveSnapshot.stop();
        state->afterVpxSaveSnapshot = {};
        state->romStart.stop();
        finishRomLoading(state);
        // Never unload a runtime under a shutdown that is still running; wait
        // only for what is left of the close deadline.
        const auto now = GetTickCount64();
        if (!kiki::native::system_retirement::wait(std::chrono::milliseconds(
                state->closeDeadline > now ? state->closeDeadline - now : 0)))
            abandonStoppingGame(state);
        // WebView2 must release its controllers before the UI thread exits COM.
        state->workspaceWindows.shutdownPlayfieldTools();
        state->sharedAccessCheck.cancel();
        state->availableUpdateCheck.stop();
        state->sharedAccessCheck.stop();
        state->selectedGamePreparation.cancel();
        state->tableAvailabilityCheck.cancel();
        state->startupLibraryLoad.stop();
        state->vpxStatusRefresh.stop();
        state->libraryRefresh.stop();
        state->storageMove.stop();
        state->storageProgress.close(false);
        state->tableFolderSync.stop();
        state->tableFolderSyncProgress.close(false);
        state->gameTableRefresh.stop();
        state->selectedGamePreparation.stop();
        state->tableAvailabilityCheck.stop();
        state->tableIntegrationScan.stop();
        if (state->tableScriptWorker.joinable()) state->tableScriptWorker.join();
        state->artworkCancel.store(true);
        state->nodeLcdCancel.store(true);
        if (state->nodeLcdWorker.joinable()) state->nodeLcdWorker.join();
        state->nodeLcdProgress.close();
        if (state->artworkWorker.joinable()) state->artworkWorker.join();
        state->artworkProgress.close();
        stopInputMonitoring(state);
        removeMainWindowTrayIcon(state);
        state->extractionCancel.store(true);
        if (state->extractionWorker.joinable())
            state->extractionWorker.join();
        // A cancelled download keeps its .part, so closing mid-transfer
        // loses nothing but the wait.
        kiki::native::game_download_window::cancelGameDownloadForShutdown();
        if (state->vpxSetupWorker.joinable())
            state->vpxSetupWorker.join();
        if (state->updateWorker.joinable())
            state->updateWorker.join();
        state->updateProgress.close();
        state->vpxSetupProgress.close();
        state->extractionProgress.close();
    }
    KillTimer(window, kPollTimer);
    KillTimer(window, kGuidedSetupGlowTimer);
    KillTimer(window, kQualificationStopTimer);
    if (state && state->font) DeleteObject(state->font);
    if (state && state->titleFont) DeleteObject(state->titleFont);
    if (state && state->cardTitleFont)
        DeleteObject(state->cardTitleFont);
    if (state && state->smallFont) DeleteObject(state->smallFont);
    if (state && state->backgroundBrush) DeleteObject(state->backgroundBrush);
    if (state && state->panelBrush) DeleteObject(state->panelBrush);
    if (state && state->editBrush) DeleteObject(state->editBrush);
    if (state && state->simpleBrush) DeleteObject(state->simpleBrush);
    if (state) {
        releaseRenderTarget(state);
        if (state->writeFactory) state->writeFactory->Release();
        if (state->d2dFactory) state->d2dFactory->Release();
    }
    PostQuitMessage(0);
}

}  // namespace kiki::gadget_app
