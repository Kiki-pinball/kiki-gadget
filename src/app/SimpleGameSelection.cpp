#include "KikiGadgetOperations.h"
#include "modules/runtime/packages/SystemTableSetup.h"
#include "LibraryArtwork.h"
#include "modules/launchpad/artwork/ArtworkDownload.h"
#include "../modules/launchpad/dashboard/InferredArtworkCache.h"

#include "modules/workspace/tooling/PlayfieldBundleLayouts.h"

namespace kiki::gadget_app {

namespace {
namespace pb = kiki::native::playfield_bundles;

std::string playfieldForGame(const kiki::native::inspect::RootReport &report,
                             const std::wstring &profile,
                             const kiki::native::MachineProfiles &catalog) {
    const auto &identity = report.identity;
    const auto id = profile.empty() ? kiki::native::wide(
        identity.gameId.empty() ? identity.titleDirectory : identity.gameId) : profile;
    return pb::modelForGame(id, kiki::native::wide(report.runtime.platform), catalog);
}

// Only the download list and playfield tools need inactive versions.
template<class Visit>
void visitLibraryRoms(AppState *state, Visit visit) {
    const auto &catalog = state->libraryProfiles.forRuntime(state->probe.path);
    for (const auto &table : state->tables) {
        if (cardLink(state, table)) continue;
        auto candidates = table.extractedRomRoots;
        const auto *saved = gameSelection(state, table, false);
        if (saved && !saved->romRoot.empty() && std::none_of(candidates.begin(), candidates.end(),
                [&](const auto &path) { return samePath(path, saved->romRoot); }))
            candidates.push_back(saved->romRoot);
        for (const auto &path : candidates) {
            if (path.empty()) continue;
            const auto &report = inspectRootForListing(state, path);
            if (report.kind == "native_system") continue;
            LaunchSettings launch;
            const bool runnable = settingsFromRoot(report, table, state->paths, &launch, catalog);
            visit(table, path, report, launch.profileId, runnable);
        }
    }
}

kiki::native::workspace::PlayfieldSources playfieldSources(AppState *state) {
    auto &profiles = state->libraryProfiles;
    const auto &catalog = profiles.forRuntime(state->settings.runtimePath);
    if (!profiles.playfields) {
        auto games = std::make_shared<pb::GamePaths>();
        visitLibraryRoms(state, [&](const auto &, const auto &path, const auto &report,
                                    const auto &profile, bool) {
            // Experimental firmware can supply artwork without a runnable profile.
            if (report.runtime.gameBinary.empty()) return;
            const auto model = playfieldForGame(report, profile, catalog);
            if (model.empty()) return;
            const auto game = report.kind == "rom_set" ? path :
                (fs::path(path) / kiki::native::wide(report.runtime.gameBinary)).wstring();
            auto &paths = (*games)[model];
            if (std::find(paths.begin(), paths.end(), game) == paths.end()) paths.push_back(game);
        });
        profiles.playfields = std::move(games);
    }
    const auto *table = selectedSimpleTable(state);
    if (!table) return {{}, profiles.playfields};
    const auto romRoot = selectedRomRoot(state, *table);
    const auto &toolSettings = state->selectedGameToolSettings;
    const auto inspected = state->inspectedRoots.find(libraryArtworkKey(romRoot));
    const auto *report = !romRoot.empty() && inspected != state->inspectedRoots.end()
        ? &inspected->second : nullptr;
    const bool identified = report &&
        (!report->identity.gameId.empty() || !report->identity.titleDirectory.empty());
    const auto &profile = toolSettings.profileId.empty() && !identified
        ? table->profileId : toolSettings.profileId;
    const auto model = report ? playfieldForGame(*report, profile, catalog)
                              : pb::modelForGame(profile, {}, catalog);
    return {model, profiles.playfields};
}

std::unique_ptr<StartupLibrary> scanLibrary(
    kiki::native::workbench::Settings settings, const PortablePaths &paths,
    const std::wstring &runtime, SessionLog &log, const std::atomic<bool> &cancel) {
    auto result = std::make_unique<StartupLibrary>();
    result->workbench = std::move(settings);
    try {
        if (cancel.load()) return result;
        result->profiles.path = runtime;
        result->profiles.catalog = kiki::native::runtimeMachineProfiles(runtime);
        std::vector<kiki::native::TableEntry> discovered;
        for (const auto &directory : result->workbench.tableDirectories) {
            if (cancel.load()) return result;
            auto entries = kiki::native::discoverRegisteredTables({directory}, &log);
            for (auto &entry : entries) discovered.push_back(std::move(entry));
        }
        std::vector<kiki::launchpad::dashboard::DiscoveredItem> items;
        for (const auto &table : discovered) items.push_back({table.directory, table.title});
        result->items = kiki::launchpad::dashboard::presentFavoritesFirstAndAlphabetically(
            items, result->workbench.dashboardPreferences);
        const auto cachePath = kiki::native::joinPath(paths.cacheDirectory, L"root-artwork.tsv");
        kiki::launchpad::dashboard::inferred_artwork_cache::load(cachePath, &result->artwork);
        bool artworkChanged = false;
        for (auto &item : result->items) {
            if (cancel.load()) return result;
            auto table = std::move(discovered[item.discoveredIndex]);
            item.discoveredIndex = result->tables.size();
            const auto identity = gameSelectionIdentity(table);
            const auto selection = std::find_if(result->workbench.gameSelections.begin(),
                result->workbench.gameSelections.end(), [&](const auto &saved) {
                    return _wcsicmp(saved.identity.c_str(), identity.c_str()) == 0;
                });
            const auto *savedSelection =
                selection == result->workbench.gameSelections.end() ? nullptr : &*selection;
            const auto rootPath = libraryArtworkRoot(table, savedSelection);
            std::wstring tableFile;
            if (selection != result->workbench.gameSelections.end()) {
                if (kiki::native::regularFile(selection->tableFile)) tableFile = selection->tableFile;
            }
            const auto key = libraryArtworkKey(rootPath);
            // Keep the inferred fallback even while custom artwork is chosen:
            // the user can remove that preference before this scan publishes.
            if (result->artwork.find(key) == result->artwork.end() &&
                kiki::native::directoryExists(rootPath)) {
                result->artwork.emplace(key,
                    kiki::launchpad::dashboard::extracted_game_artwork::discover(rootPath));
                artworkChanged = true;
            }
            item.artworkPath = libraryArtworkPath(table, savedSelection, item.artworkPath, result->artwork);
            auto root = result->roots.find(key);
            if (!rootPath.empty() && root == result->roots.end())
                root = result->roots.emplace(key, kiki::native::inspect::inspectRoot(rootPath)).first;
            result->readiness.push_back(kiki::native::game_readiness::fromAvailableLaunchPaths(
                root != result->roots.end() && extractedRomMatchesTableProfile(
                    table, root->second, paths, result->profiles.forRuntime(runtime)),
                !tableFile.empty(),
                !kiki::native::managed_vpx::existingTableSidecar(tableFile).empty()));
            result->tables.push_back(std::move(table));
        }
        if (artworkChanged && !cancel.load())
            kiki::launchpad::dashboard::inferred_artwork_cache::save(cachePath, result->artwork);
    } catch (const std::exception &error) {
        result->error = L"The library could not be loaded: " + kiki::native::wide(error.what());
        result->tables.clear();
        result->items.clear();
        result->readiness.clear();
    }
    return result;
}
}  // namespace

const std::vector<InstalledRom> &installedRoms(AppState *state) {
    auto &profiles = state->libraryProfiles;
    if (profiles.installations) return *profiles.installations;
    const auto &catalog = profiles.forRuntime(state->probe.path);
    std::vector<InstalledRom> installations;
    visitLibraryRoms(state, [&](const auto &table, const auto &path, const auto &,
                                const auto &profile, bool runnable) {
        if (runnable && !profile.empty() && std::any_of(catalog.begin(), catalog.end(), [&](const auto &entry) {
                return _wcsicmp(entry.profileId.c_str(), profile.c_str()) == 0;
            })) installations.push_back({profile, table.directory, path});
    });
    return profiles.installations.emplace(std::move(installations));
}

void beginStartupLibrary(AppState *state) {
    for (const auto &control : state->pageControls) {
        const int id = GetDlgCtrlID(control.window);
        if (id == IdSimpleWindowClose || id == IdSimpleWindowMinimize ||
            id == IdSimpleWindowMaximize || !IsWindowEnabled(control.window)) continue;
        state->startupDisabledControls.push_back(control.window);
        EnableWindow(control.window, FALSE);
    }
    const auto paths = state->paths;
    SessionLog *log = &state->log;
    try {
        state->startupLibraryLoad.start([settings = state->workbench, paths, log, runtime = state->probe.path](const std::atomic<bool> &cancel) mutable {
            // Leftovers of earlier launches go first; this never touches saves.
            kiki::table_actions::sweep(paths.dataRoot, cancel);
            return scanLibrary(std::move(settings), paths, runtime, *log, cancel);
        });
    } catch (const std::exception &) {
        state->startupLibraryError = L"The library loader could not start. Please restart Gadget.";
    }
}

void finishStartupLibrary(AppState *state) {
    state->startupLoading = false;
    if (state->closeAfterStartup) {
        PostMessageW(state->window, WM_CLOSE, 0, 0);
        return;
    }
    std::unique_ptr<StartupLibrary> result;
    try { result = state->startupLibraryLoad.take(); }
    catch (const std::exception &error) {
        state->startupLibraryError = L"The library could not be loaded: " + kiki::native::wide(error.what());
    }
    if (!result) {
        result = std::make_unique<StartupLibrary>();
        result->error = state->startupLibraryError;
    }
    state->tables = std::move(result->tables);
    state->dashboardItems = std::move(result->items);
    state->gameReadiness = std::move(result->readiness);
    state->libraryProfiles = std::move(result->profiles);
    state->inspectedRoots = std::move(result->roots);
    state->inferredRootArtwork = std::move(result->artwork);
    state->inferredArtworkLoaded = true;
    for (HWND control : state->startupDisabledControls) EnableWindow(control, TRUE);
    state->startupDisabledControls.clear();
    refreshArtworkInstalledState(state);
    HWND list = GetDlgItem(state->window, IdSimpleTableList);
    SendMessageW(list, LB_RESETCONTENT, 0, 0);
    if (!state->tables.empty()) SendMessageW(list, LB_SETCURSEL, 0, 0);
    rebuildGalleryConfigurationTooltips(list);
    refreshVpxStatus(state);
    refreshSimpleSelection(state);
    if (!result->error.empty()) {
        state->startupAutoStart = false;
        appendStatus(state, result->error);
        kiki::native::notice::show(state->window, result->error.c_str(), L"Library loading", MB_OK | MB_ICONWARNING);
    }
    logStartupStage(state, L"library ready");
    if (!state->startupReplayLog.empty())
        state->workspaceWindows.showLedReplayLog(state->startupReplayLog);
    PostMessageW(state->window, kShowReleaseNotesMessage, 0, 0);
    redrawWindowAndChildren(state->window);
}

void refreshSimpleSelection(AppState *state) {
    auto stepStarted = GetTickCount64();
    const auto noteStep = [&](const wchar_t *name) {
        const auto now = GetTickCount64();
        if (now - stepStarted >= 50)
            state->log.write(L"[selection-ui] " + std::wstring(name) + L"_ms=" +
                std::to_wstring(now - stepStarted));
        stepStarted = now;
    };
    beginTableIntegrationScan(state);
    noteStep(L"identify");
    synchronizeSelectedGameState(state);
    refreshSelectedTableAvailability(state);
    noteStep(L"prepare-request");
    if (!state->libraryAvailable()) {
        refreshRunInVpxAction(state);
        showLaunchpad(state);
        return;
    }
    const auto *table = selectedSimpleTable(state);
    if (!table) {
        for (int id : {kMaintainOpenFolder, kMaintainOpenManual, kMaintainDriveTables, kMaintainBugs})
            ShowWindow(GetDlgItem(state->window, id), SW_HIDE);
        EnableWindow(GetDlgItem(state->window, kMaintainBackglass), FALSE);
        EnableWindow(GetDlgItem(state->window, kMaintainTopper), FALSE);
        refreshSelectedBackglassState(state);
        refreshSelectedTopperState(state);
        state->achievements.followSelectedGame();
        refreshDebugLogsControl(state, nullptr);
        setControlText(state->window, IdSimpleTableDetail,
                       L"Your Kiki library is empty. Choose Add game to register an existing table folder, use an existing extraction, or import an archive or image.\r\n\r\nKiki no longer adds folders merely because they are present under Tables.");
        refreshRunInVpxAction(state);
        EnableWindow(GetDlgItem(state->window, IdSimplePlay), FALSE);
        EnableWindow(GetDlgItem(state->window, IdSimpleRunRom), FALSE);
        EnableWindow(GetDlgItem(state->window, IdSimpleTableFileBrowse), FALSE);
        EnableWindow(GetDlgItem(state->window, IdSimpleRomRootBrowse), FALSE);
        ShowWindow(GetDlgItem(state->window, IdSimpleTablesBrowse), SW_HIDE);
        ShowWindow(GetDlgItem(state->window, IdSimplePlay), SW_SHOW);
        showLaunchpad(state);
        redrawWindowAndChildren(state->window);
        return;
    }
    refreshSelectedTableReadiness(state);
    noteStep(L"readiness");
    for (int id : {kMaintainOpenFolder, kMaintainOpenManual, kMaintainDriveTables, kMaintainBugs})
        ShowWindow(GetDlgItem(state->window, id),
                   state->launchpadPage == LaunchpadPage::Games &&
                       (id != kMaintainDriveTables || state->sharedAccess) &&
                       (id != kMaintainOpenManual || selectedTableUsesKiki(state)) ? SW_SHOW
                                                                 : SW_HIDE);
    EnableWindow(GetDlgItem(state->window, kMaintainBackglass), TRUE);
    EnableWindow(GetDlgItem(state->window, kMaintainTopper), TRUE);
    refreshSelectedBackglassState(state);
    refreshSelectedTopperState(state);
    noteStep(L"media");
    state->achievements.followSelectedGame();
    noteStep(L"achievements");
    refreshDebugLogsControl(state, table);
    const std::wstring tableFile = selectedTableFile(state, *table);
    const std::wstring romRoot = selectedRomRoot(state, *table);
    const bool romReady = selectedRomReady(state);
    const std::wstring selectedName = selectedDashboardDisplayName(state);
    std::wstring detail = selectedName + L"\r\n\r\n";
    if (state->gamePreparationStatus.loading()) detail += L"Loading game data...\r\n\r\n";
    else if (!state->gamePreparationStatus.error().empty())
        detail += state->gamePreparationStatus.error() + L"\r\n\r\n";
    if (table->standaloneExtractedRoot && romReady)
        detail += L"STANDALONE EXTRACTED ROM\r\nThe game is ready for ROM Test and authoring tools, but it is not configured to be used with VPX yet.\r\n"
                  L"Right-click this card and choose Configure for VPX when you are ready. The extracted source remains untouched.\r\n\r\n";
    else if (tableFile.empty() && romReady)
        detail += L"ROM-ONLY WORKSPACE\r\nThe game is ready. Add or choose a .vpx table later.\r\n"
                  L"Workspace: " + table->directory + L"\r\n\r\n";
    detail += L"TABLE FILE\r\n";
    detail += tableFile.empty() ? L"Not chosen yet" : tableFile;
    if (selectedTableUsesKiki(state)) {
        detail += L"\r\n\r\nSTANDALONE ROM\r\n";
        detail += romReady ? romRoot : L"Not chosen yet";
        detail += L"\r\n\r\nThese are independent choices. ROM Test does not read the table or its INI.";
    } else detail += L"\r\n\r\n" + table->integrationDetail;
    setControlText(state->window, IdSimpleTableDetail, detail);
    auto toolSettings = state->selectedGameToolSettings;
    toolSettings.runtimePath = state->settings.runtimePath;
    noteStep(L"details");
    state->workspaceWindows.setGameScope(table->title, selectedName,
                                          table->directory,
                                          gameSelectionIdentity(*table), toolSettings, tableFile,
                                          [state] { return playfieldSources(state); });
    noteStep(L"tool-scope");
    const bool selectionUnlocked = !state->runtime->running();
    EnableWindow(GetDlgItem(state->window, IdSimpleRefreshGame), selectionUnlocked && !(state->romStart.busy() || (state->vpxSaveSnapshot.busy() || state->vpxLaunchPreparation.busy())) && !state->gameTableRefresh.busy());
    EnableWindow(GetDlgItem(state->window, IdSimplePlay), TRUE);
    EnableWindow(GetDlgItem(state->window, IdSimpleRunRom), selectedTableUsesKiki(state));
    EnableWindow(GetDlgItem(state->window, IdSimpleTableFileBrowse),
                 selectionUnlocked);
    EnableWindow(GetDlgItem(state->window, IdSimpleRomRootBrowse),
                 selectionUnlocked);
    for (int id : {IdSimpleAddGameCard, IdSimpleTablesBrowse,
                   IdSimpleRefresh})
        EnableWindow(GetDlgItem(state->window, id), selectionUnlocked);
    SetWindowTextW(GetDlgItem(state->window, IdSimpleTableFileBrowse),
                   tableFile.empty() ? L"Choose table..." : L"Change table...");
    SetWindowTextW(GetDlgItem(state->window, IdSimpleRomRootBrowse),
                   romReady ? L"Change ROM..." : L"Choose ROM...");
    refreshRunInVpxAction(state);
    refreshRomAction(state);
    ShowWindow(GetDlgItem(state->window, IdSimplePlay), SW_SHOW);
    ShowWindow(GetDlgItem(state->window, IdSimpleTablesBrowse), SW_HIDE);
    noteStep(L"controls");
    showLaunchpad(state);
    redrawWindowAndChildren(state->window);
    noteStep(L"visibility");
}

void refreshVpxStatus(AppState *state) {
    if (state->vpxSetupRunning.load() || state->startupLoading) return;
    const auto executable = findVpxExecutable(state);
    state->vpxStatusRefresh.request([executable](const auto &cancel) {
        VpxStatusResult result;
        result.executable = executable;
        if (!executable.empty() && !cancel.load()) {
            kiki::native::visual_pinball_update::installedRevision(
                executable, &result.revision, &result.version);
            result.readiness = kiki::native::vpxsetup::inspectCached(executable);
        }
        return result;
    });
    setControlText(state->window, IdSimpleVpxStatus, L"Checking VPX installation...");
    usePollTimerIntervalAppropriateForVisibleWork(state);
}

void finishVpxStatusRefresh(AppState *state) {
    std::unique_ptr<VpxStatusResult> result;
    try { result = state->vpxStatusRefresh.take(); }
    catch (const std::exception &error) {
        state->startupAutoStart = false;
        appendStatus(state, L"VPX status could not be checked: " + kiki::native::wide(error.what()));
    }
    if (!result) return;
    const bool autoStart = std::exchange(state->startupAutoStart, false);
    if (state->vpxSetupRunning.load()) return;
    const auto selectedVpx = findVpxExecutable(state);
    if (!samePath(result->executable, selectedVpx)) return;
    {
        const bool wasSetupReady = state->setupReady();
        state->selectedVpxRevision = result->revision;
        bool readyToUse = false;
        if (!selectedVpx.empty()) {
            const auto &visualPinballVersion = result->version;
            // An executable without a readable product version must not be
            // presented as any specific release.
            const std::wstring visualPinballLabel =
                visualPinballVersion.empty()
                    ? L"VPX (unknown version)"
                    : L"VPX " + visualPinballVersion;
            const auto &ready = result->readiness;
            readyToUse = ready.ready() && state->probe.ready;
            if (ready.ready()) {
                setControlText(state->window, IdSimpleVpxStatus,
                               visualPinballLabel + L" + Kiki support ready  -  " +
                                   selectedVpx);
                SetWindowTextW(GetDlgItem(state->window, IdSimpleVpxBrowse),
                               L"VPX...");
            } else {
                std::wstring missing;
                if (ready.requiredFilesPresent()) {
                    const std::wstring problems =
                        kiki::native::vpxsetup::packageProblemsMessage(ready);
                    missing = problems.empty()
                        ? L"matched-package verification"
                        : L"matched-package verification (" + problems + L")";
                } else {
                    if (!ready.plugin) missing += L"plugin";
                    if (!ready.runtime) {
                        if (!missing.empty()) missing += L", ";
                        missing += L"runtime";
                    }
                    if (!ready.egl || !ready.gles) {
                        if (!missing.empty()) missing += L", ";
                        missing += L"EGL/GLES display backend";
                    }
                    if (!ready.controller) {
                        if (!missing.empty()) missing += L", ";
                        missing += L"plugin-owned controller loader";
                    }
                    if (!ready.packageManifest) {
                        if (!missing.empty()) missing += L", ";
                        missing += L"package manifest";
                    }
                }
                setControlText(state->window, IdSimpleVpxStatus,
                               visualPinballLabel + L" found; Kiki setup is missing " +
                                   missing + L".  -  " + selectedVpx);
                SetWindowTextW(GetDlgItem(state->window, IdSimpleVpxBrowse),
                               L"Install Kiki");
            }
        } else {
            const std::wstring configured =
                state->setupSelections.selectedVpxExecutable;
            setControlText(
                state->window, IdSimpleVpxStatus,
                configured.empty()
                    ? L"Choose the VPinballX_BGFX64.exe program from an existing VPX installationâ€”not a .vpx tableâ€”then Kiki will check its revision and install matched support."
                    : kiki::native::visual_pinball_update::installationVersionProblem(configured));
            SetWindowTextW(GetDlgItem(state->window, IdSimpleVpxBrowse),
                           L"VPX...");
        }
        state->setupState = setupReadiness(false, state->setupSelections.vpxWasSelected(), readyToUse);
        if (state->setupReady()) state->openedLibrary = false;
        state->log.write(std::wstring(L"[setup] state=") + (state->setupReady() ? L"Ready" : L"Needs attention") +
            L" library_games=" + std::to_wstring(state->tables.size()));
        state->setupDetail = controlText(state->window, IdSimpleVpxStatus);
        if (!state->probe.ready && !state->probe.detail.empty()) state->setupDetail += L"\n" + state->probe.detail;
        const auto action = state->openedLibrary ? native::setup_selections::PrimaryAction::AddGame
            : kiki::native::setup_selections::primaryAction(
            state->setupSelections.vpxWasSelected(), !selectedVpx.empty(),
            state->setupReady());
        HWND guided = GetDlgItem(state->window, IdSimpleGuidedSetup);
        SetWindowTextW(guided,
            kiki::native::setup_selections::primaryActionLabel(action));
        SetWindowLongPtrW(guided, GWLP_USERDATA,
            action != kiki::native::setup_selections::PrimaryAction::AttentionNeeded);
        if (!state->libraryAvailable() && state->setupState == SetupReadiness::NeedsSetup)
            SetTimer(state->window, kGuidedSetupGlowTimer, 40, nullptr);
        else
            KillTimer(state->window, kGuidedSetupGlowTimer);
        if (state->setupReady() && !wasSetupReady) refreshSimpleSelection(state);
        else showLaunchpad(state);
        if (autoStart && state->setupReady()) PostMessageW(state->window, kAutoStartMessage, 0, 0);
        InvalidateRect(guided, nullptr, TRUE);
        // A setup-state change also clears any aura around the primary button.
        InvalidateRect(state->window, nullptr, FALSE);
        return;
    }
}

void refreshSimpleTables(AppState *state, std::function<void()> afterRefresh) {
    state->refreshedGameTables.clear();
    // The next selection refresh checks linked-table availability again.
    state->tableAvailabilityRequest.clear();
    const auto *previous = selectedSimpleTable(state);
    if (!state->libraryRefresh.busy())
        state->libraryRefreshSelection = previous ? previous->directory : std::wstring();
    if (afterRefresh) {
        auto previous = std::move(state->libraryRefreshContinuation);
        state->libraryRefreshContinuation = [previous = std::move(previous), next = std::move(afterRefresh)] {
            if (previous) previous();
            next();
        };
    }
    const auto paths = state->paths;
    SessionLog *log = &state->log;
    state->libraryRefresh.request([settings = state->workbench, paths, log, runtime = state->probe.path](const auto &cancel) mutable {
        const auto started = GetTickCount64();
        auto result = scanLibrary(std::move(settings), paths, runtime, *log, cancel);
        log->write(L"[library] background scan_ms=" + std::to_wstring(GetTickCount64() - started));
        return std::move(*result);
    });
    refreshRunInVpxAction(state);
    refreshRomAction(state);
    usePollTimerIntervalAppropriateForVisibleWork(state);
    InvalidateRect(GetDlgItem(state->window, IdSimpleTableList), nullptr, FALSE);
}

bool libraryInventoryCanChange(AppState *state) {
    // Modal pickers and context menus may retain a pointer into the current
    // table inventory. Leave the completed snapshot queued until they close.
    GUITHREADINFO gui{};
    gui.cbSize = sizeof(gui);
    if (state->romStart.busy() || (state->vpxSaveSnapshot.busy() || state->vpxLaunchPreparation.busy()) || state->romLoading.active() || state->runtime->running() ||
        state->remoteSession.running() || state->managedVpxProcess || state->vpxLoading ||
        state->checkingNewerTable || state->vpxSetupRunning.load() || !IsWindowEnabled(state->window) ||
        (GetGUIThreadInfo(0, &gui) && (gui.flags & GUI_INMENUMODE))) return false;
    return true;
}

void finishLibraryRefresh(AppState *state) {
    if (!libraryInventoryCanChange(state) || state->gameTableRefresh.busy()) return;
    std::unique_ptr<StartupLibrary> result;
    try { result = state->libraryRefresh.take(); }
    catch (const std::exception &error) {
        appendStatus(state, L"The library could not be refreshed: " + kiki::native::wide(error.what()));
        state->libraryRefreshContinuation = {};
        refreshRunInVpxAction(state);
        refreshRomAction(state);
        InvalidateRect(GetDlgItem(state->window, IdSimpleTableList), nullptr, FALSE);
    }
    if (!result) return;
    auto continuation = std::move(state->libraryRefreshContinuation);
    state->libraryRefreshContinuation = {};
    if (!result->error.empty()) {
        appendStatus(state, result->error);
        refreshRunInVpxAction(state);
        refreshRomAction(state);
        InvalidateRect(GetDlgItem(state->window, IdSimpleTableList), nullptr, FALSE);
        return;
    }
    // A targeted refresh may have finished after this whole-library scan began.
    for (auto &table : result->tables) {
        const auto refreshed = state->refreshedGameTables.find(lowercase(table.directory));
        if (refreshed != state->refreshedGameTables.end()) table.tableFiles = refreshed->second;
    }
    state->refreshedGameTables.clear();
    const auto started = GetTickCount64();
    auto stepStarted = started;
    const auto noteStep = [&](const wchar_t *name) {
        const auto now = GetTickCount64();
        state->log.write(L"[library] " + std::wstring(name) + L"_ms=" +
            std::to_wstring(now - stepStarted));
        stepStarted = now;
    };
    // Preferences may change while scanning. Apply their current presentation
    // to the fresh file inventory rather than overwriting newer user choices.
    std::vector<kiki::launchpad::dashboard::DiscoveredItem> discovered;
    for (const auto &table : result->tables) discovered.push_back({table.directory, table.title});
    auto items = kiki::launchpad::dashboard::presentFavoritesFirstAndAlphabetically(
        discovered, state->workbench.dashboardPreferences);
    state->tables.clear();
    state->gameReadiness.clear();
    for (auto &item : items) {
        const auto index = item.discoveredIndex;
        item.artworkPath = libraryArtworkPath(result->tables[index],
            gameSelection(state, result->tables[index], false), item.artworkPath, result->artwork);
        item.discoveredIndex = state->tables.size();
        state->tables.push_back(std::move(result->tables[index]));
        state->gameReadiness.push_back(result->readiness[index]);
    }
    state->dashboardItems = std::move(items);
    state->libraryProfiles = std::move(result->profiles);
    state->inspectedRoots = std::move(result->roots);
    state->inferredRootArtwork = std::move(result->artwork);
    state->inferredArtworkLoaded = true;
    state->tableIntegrationsCurrent = false;
    state->gamePreparationStatus.invalidate();
    noteStep(L"adopt");
    HWND list = GetDlgItem(state->window, IdSimpleTableList);
    SendMessageW(list, LB_RESETCONTENT, 0, 0);
    size_t selected = 0;
    for (size_t index = 0; index < state->tables.size(); ++index) {
        const auto label = dashboardDisplayName(state, index);
        SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
        if (samePath(state->tables[index].directory, state->libraryRefreshSelection)) selected = index;
    }
    if (!state->tables.empty()) SendMessageW(list, LB_SETCURSEL, selected, 0);
    state->libraryRefreshSelection.clear();
    rebuildGalleryConfigurationTooltips(list);
    noteStep(L"gallery");
    // A new inventory changes card contents and grid geometry, not the shell's
    // control rectangles. Relaying out every hidden page here is unnecessary.
    InvalidateRect(list, nullptr, FALSE);
    // Compare local VPX dates only after refreshing the files, never while browsing.
    checkForNewerTable(state);
    refreshSimpleSelection(state);
    noteStep(L"selection");
    state->log.write(L"[library] apply_ms=" + std::to_wstring(GetTickCount64() - started));
    if (continuation) continuation();
    usePollTimerIntervalAppropriateForVisibleWork(state);
}

}  // namespace kiki::gadget_app
