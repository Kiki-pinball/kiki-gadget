#include "SavedLibrary.h"
#include "KikiGadgetOperations.h"
#include "modules/runtime/packages/SystemTableSetup.h"
#include "modules/vpx/table_script/PinMameRoms.h"
#include "modules/launchpad/dashboard/GamePresentation.h"
#include "TableFileAcceptance.h"
#include "DifPatchCommand.h"
#include "modules/game_library/workbench/NewerTable.h"
#include "modules/game_library/workbench/TableFilename.h"
#include "GamePreparationMutex.h"
#include "GamePreparationSource.h"
#include "GamePreparationPaths.h"
#include "SystemGamePreparation.h"
#include "SystemTableSelection.h"
#include "platform/windows/CentralDataRoot.h"
#include "modules/launchpad/achievements/AchievementLibrary.h"
#include "modules/runtime/host/RuntimeHostDetail.h"
#include "modules/runtime/sessions/ManagedVpxSession.h"
#include "modules/game_library/stern/SternGameCode.h"
#include "modules/game_import/game_download/GameDownloadPlan.h"
#include "modules/game_import/archive/rom_set/RomSet.h"
#include "../modules/game_library/paths/NearbyFolder.h"

namespace kiki::gadget_app {
namespace {

struct GamePreparationRequest {
    kiki::native::TableEntry table;
    PortablePaths paths;
    std::wstring key, tableFile, romRoot, runtimePath;
    bool reviewSaves = false;
    bool debugLogs = false;
};

void recoverGamePlayers(const PortablePaths &paths, const std::wstring &statePath,
                        SelectedGamePreparationResult &result) {
    // The central store is a fresh start, not an identity migration from tables.
    if (fs::path(paths.dataRoot) == fs::path(kiki::native::centralDataRoot())) return;
    const fs::path playerStore = fs::path(paths.configDirectory) /
        L"insider-connected-players.json";
    if (!fs::is_regular_file(playerStore)) return;
    kiki::native::ic::PlayerStore players;
    std::wstring error;
    std::vector<kiki::native::ic::SavedIdentityRecovery> recoveries;
    if (!players.load(playerStore.wstring(), &error) ||
        !kiki::native::ic::findSavedIdentityRecoveries(
            players, {statePath}, &recoveries, &error)) {
        result.messages.push_back(L"Saved IC identities could not be checked: " + error);
        return;
    }
    if (recoveries.empty()) return;
    std::wstring backup;
    if (!kiki::native::ic::applySavedIdentityRecoveries(&players,
            playerStore.wstring(), (fs::path(paths.backupDirectory) /
                L"insider-connected-players-before-identity-recovery.json").wstring(),
            {statePath}, recoveries, &backup, &error)) {
        result.messages.push_back(L"Saved IC identity recovery failed: " + error);
        return;
    }
    for (const auto &recovery : recoveries) {
        result.recoveredIdentities.push_back({recovery.currentUuid, recovery.savedUuid});
        result.messages.push_back(L"Recovered " + kiki::native::wide(recovery.displayName) +
            L"'s existing IC identity and saved game data. Backup: " + backup);
    }
}

SelectedGamePreparationResult prepareSelectedGame(
    const GamePreparationRequest &request, const std::atomic<bool> &cancel) {
    SelectedGamePreparationResult result;
    result.request = request.key;
    const auto started = request.debugLogs ? GetTickCount64() : 0;
    const auto &paths = request.paths;
    const auto tableFile = kiki::native::regularFile(request.tableFile)
        ? request.tableFile : std::wstring();
    LaunchSettings rootSettings;
    if (!request.romRoot.empty())
        settingsFromRoot(kiki::native::inspect::inspectRoot(request.romRoot),
                         request.table, paths, &rootSettings, request.runtimePath);
    if (cancel.load()) return result;
    const auto preparationPaths = gamePreparationPaths(
        tableFile, request.table.profileId, rootSettings);
    preparationPaths.useMatchingTableState(rootSettings);
    result.profileId = preparationPaths.profile;
    result.statePath = preparationPaths.state;
    const auto image = preparationPaths.forTable && !preparationPaths.useSelectedRom
        ? kiki::native::managed_vpx::resolvedTableImagePath(tableFile, result.profileId,
              *native::runtimeMachineProfiles(request.runtimePath))
        : request.romRoot;
    result.toolSettings = rootSettings;
    if (result.toolSettings.profileId.empty() && !image.empty())
        settingsFromRoot(kiki::native::inspect::inspectRoot(image),
                         request.table, paths, &result.toolSettings, request.runtimePath);
    if (result.toolSettings.profileId.empty()) result.toolSettings.profileId = result.profileId;
    preparationPaths.useMatchingTableState(result.toolSettings);
    if (cancel.load()) return result;
    if (result.statePath.empty() || result.profileId.empty()) {
        result.needsSetup = true;
        return result;
    }

    const std::lock_guard<std::mutex> preparing(gamePreparationMutex());
    if (cancel.load()) return result;
    std::wstring error;
    if (preparationPaths.forTable) {
        const auto existing = kiki::native::managed_vpx::existingTableStatePaths(
            tableFile, result.profileId, &error);
        if (!error.empty()) result.messages.push_back(error);
        for (const auto &path : existing) {
            if (cancel.load()) return result;
            if (!kiki::native::detail::reconnectCentralGameData(path, paths.dataRoot, &error))
                result.messages.push_back(error);
        }
    }
    if (cancel.load()) return result;
    std::wstring progressNotice;
    if (!kiki::native::detail::prepareGameStateForLaunch(image, result.statePath,
            result.profileId, &error, &progressNotice)) {
        std::error_code ec;
        if (!image.empty() && fs::symlink_status(image, ec).type() == fs::file_type::not_found) {
            result.error = L"Could not find the ROM for " + result.profileId +
                L".\r\n\r\nCheck the ROM ZIP or extracted folder in:\r\n" + fs::path(image).parent_path().wstring();
        } else {
            result.error = error + L"\r\n\r\nROM: " + result.profileId +
                L"\r\n" + (image.empty() ? L"(not selected)" : image);
        }
        return result;
    }
    if (!progressNotice.empty()) result.logLines.push_back(progressNotice);
    if (cancel.load()) return result;
    recoverGamePlayers(paths, result.statePath, result);
    if (!kiki::native::achievements::prepareHighScores(result.statePath,
            fs::path(paths.dataRoot) / L"high-scores", &error))
        result.messages.push_back(L"High scores could not be prepared: " + error);
    if (cancel.load()) return result;
    if (!kiki::native::achievements::prepareAchievementHistory(result.profileId,
            result.statePath, fs::path(paths.dataRoot) / L"achievement-history", &error))
        result.messages.push_back(L"Achievement history could not be prepared: " + error);
    if (cancel.load()) return result;
    {
        kiki::native::achievements::Library library;
        library.useBundledCatalogues();
        library.setDataRoot(paths.dataRoot);
        if (!library.initialize({}, GetModuleHandleW(nullptr), &error) ||
            !library.provisionForGame(result.profileId, result.statePath, &error))
            result.messages.push_back(L"Achievements could not be prepared: " + error);
    }
    if (cancel.load()) return result;
    const auto playerStore = (fs::path(paths.configDirectory) /
        L"insider-connected-players.json").wstring();
    if (!kiki::native::detail::provisionInsiderAvatars(GetModuleHandleW(nullptr),
            result.statePath, nullptr, &error, paths.dataRoot))
        result.messages.push_back(L"Insider avatars could not be prepared: " + error);
    if (!kiki::native::detail::configureSharedPlayerStore(result.statePath, playerStore, &error))
        result.messages.push_back(L"The shared Insider Connected player store could not be connected: " + error);
    if (request.reviewSaves && !kiki::native::detail::inspectSaveUpgrade(result.statePath, result.profileId,
            &result.saveReview, &error)) {
        result.error = error;
        return result;
    }
    if (!result.saveReview.notice.empty()) result.messages.push_back(result.saveReview.notice);
    // Run ROM can select a newer image while the VPX sidecar still names the
    // old profile. Prepare that destination too; compare saves only on request.
    if (!rootSettings.statePath.empty() && rootSettings.statePath != result.statePath &&
        !rootSettings.profileId.empty()) {
        if (!kiki::native::detail::prepareGameStateForLaunch(request.romRoot, rootSettings.statePath,
                rootSettings.profileId, &error, &progressNotice)) {
            result.error = L"Required runtime files could not be prepared for " + rootSettings.profileId +
                L": " + error + L"\r\nROM root: " + request.romRoot;
            return result;
        }
        if (!progressNotice.empty()) result.logLines.push_back(progressNotice);
        if (request.reviewSaves && result.saveReview.options.empty() &&
            !kiki::native::detail::inspectSaveUpgrade(rootSettings.statePath, rootSettings.profileId,
                &result.saveReview, &error)) {
            result.error = error; return result;
        }
        if (!result.saveReview.notice.empty()) result.messages.push_back(result.saveReview.notice);
    }
    result.savesReady = true;
    if (request.debugLogs)
        result.logLines.push_back(std::wstring(L"[selection] game data prepared ") +
            (fs::path(paths.dataRoot) == fs::path(kiki::native::centralDataRoot())
                ? L"on worker in " : L"for portable data in ") +
            std::to_wstring(GetTickCount64() - started) + L" ms: " + result.profileId);
    return result;
}

}  // namespace

std::wstring selectedTableFile(AppState *state,
                               const kiki::native::TableEntry &table) {
    const auto *selection = gameSelection(state, table, false);
    return selection ? selection->tableFile : std::wstring();
}

std::wstring selectedRomRoot(AppState *state,
                             const kiki::native::TableEntry &table) {
    if (table.integration != TableIntegration::Kiki) return {};
    const auto *selection = gameSelection(state, table, false);
    // The saved choice is used as saved. A ROM folder that has since been
    // moved fails where it is used; Sync table folders once reconnects it.
    if (selection && !selection->romRoot.empty()) return selection->romRoot;
    return table.extractedRomRoots.size() == 1
        ? table.extractedRomRoots.front() : std::wstring();
}

RomDetail romDetail(AppState *state, const kiki::native::TableEntry *table,
                    bool fullPath) {
    using kiki::native::table_script::RomRequirement;
    if (!state || !table) return {L"Not selected", true};
    if (table->integration == TableIntegration::Kiki) {
        const std::wstring root = selectedRomRoot(state, *table);
        if (root.empty()) return {L"Not selected", true};
        return {fullPath ? root : kiki::launchpad::dashboard::selectedPathName(root), false};
    }
    if (table->integration == TableIntegration::Vpmu && table->pinMameRom.name.empty())
        return {L"Managed by VPMU", false};
    switch (table->pinMameRom.requirement) {
    case RomRequirement::Required: {
        return {kiki::native::wide(table->pinMameRom.name) + L".zip", false};
    }
    case RomRequirement::None:
        return {L"No external ROM required", false};
    default:
        return {L"ROM requirement unidentified", true};
    }
}

const kiki::native::inspect::RootReport &inspectRootForListing(
    AppState *state, const std::wstring &rootPath) {
    static const kiki::native::inspect::RootReport kNoRoot;
    if (rootPath.empty()) return kNoRoot;
    const std::wstring key =
        lowercase(fs::path(rootPath).lexically_normal().wstring());
    auto cached = state->inspectedRoots.find(key);
    if (cached == state->inspectedRoots.end())
        cached = state->inspectedRoots
                     .emplace(key, kiki::native::inspect::inspectRoot(rootPath))
                     .first;
    return cached->second;
}

void forgetInspectedRoots(AppState *state) {
    if (state) {
        state->inspectedRoots.clear();
        state->libraryProfiles.forgetVersions();
        state->tableIntegrationsCurrent = false;
        state->gamePreparationStatus.invalidate();
    }
}

std::wstring selectedTableProfileId(
    AppState *state, const kiki::native::TableEntry &table) {
    if (table.integration != TableIntegration::Kiki) return {};
    const auto edition = selectedVpxRom(state, table);
    if (!edition.profileId.empty()) return edition.profileId;
    const std::wstring tableFile = selectedTableFile(state, table);
    std::wstring profile =
        kiki::native::managed_vpx::resolvedTableProfileId(
            tableFile, table.profileId);
    if (!profile.empty()) return profile;

    const std::wstring rootPath = selectedRomRoot(state, table);
    if (rootPath.empty()) return {};
    LaunchSettings selected;
    return settingsFromRoot(inspectRootForListing(state, rootPath), table,
                            state->paths, &selected, state->probe.path)
        ? selected.profileId : std::wstring();
}

std::wstring selectedVpxStatePath(
    AppState *state, const kiki::native::TableEntry &table) {
    const auto selected = selectedVpxRom(state, table);
    if (!selected.statePath.empty()) return selected.statePath;
    const std::wstring tableFile = selectedTableFile(state, table);
    return kiki::native::managed_vpx::resolvedTableStatePath(
        tableFile, selectedTableProfileId(state, table));
}

LaunchSettings selectedVpxRom(AppState *state, const native::TableEntry &table) {
    const auto root = selectedRomRoot(state, table);
    if (root.empty() || _wcsicmp(fs::path(root).extension().c_str(), L".zip") != 0) return {};
    LaunchSettings selected;
    if (!settingsFromRoot(inspectRootForListing(state, root), table, state->paths,
                          &selected, state->probe.path)) return {};
    const auto paths = gamePreparationPaths(selectedTableFile(state, table), table.profileId, selected);
    if (!paths.useSelectedRom) return {};
    paths.useMatchingTableState(selected);
    return selected;
}

std::wstring synchronizeSelectedGameState(AppState *state, GameStateUse use) {
    if (!state) return {};
    const auto *table = selectedSimpleTable(state);
    GamePreparationRequest request;
    if (table && table->integration == TableIntegration::Kiki) {
        request.table = *table;
        request.paths = state->paths;
        request.runtimePath = state->probe.path;
        request.debugLogs = state->settings.debugLogs;
        const auto *selection = gameSelection(state, *table, false);
        request.tableFile = selection ? selection->tableFile : std::wstring();
        request.romRoot = selectedRomRoot(state, *table);
        request.reviewSaves = use == GameStateUse::ReviewSaves;
        request.key = gamePreparationIdentity({table->directory, table->profileId,
            request.tableFile, request.romRoot});
        // A completed download takes effect on the next preparation without
        // cancelling an in-flight launch or scheduling any background traffic.
        request.key += L"|runtime:" + request.runtimePath;
        request.key += L"|insider:" + std::to_wstring(state->insiderArtworkRevision);
    }
    if (request.reviewSaves) state->gamePreparationStatus.invalidate();
    const bool prepare = use != GameStateUse::Browse;
    if (!state->gamePreparationStatus.begin(request.key, prepare))
        return state->selectedGameStatePath;
    state->selectedGamePreparationContinuation = {};
    state->selectedGameStatePath.clear();
    state->selectedGameProfileId.clear();
    state->selectedGameToolSettings = {};
    if (!prepare || request.key.empty()) {
        state->selectedGamePreparation.cancel();
        if (request.key.empty()) return {};
        // Keep offline tools and the viewer pointed at this selection without
        // opening the ROM or creating, upgrading or redirecting any saves.
        auto &tools = state->selectedGameToolSettings;
        tools.profileId = state->selectedGameProfileId = table->profileId;
        tools.gamePath = request.romRoot;
        return state->selectedGameStatePath;
    }
    auto preparation = [request = std::move(request)](const std::atomic<bool> &cancel) {
        return prepareSelectedGame(request, cancel);
    };
    if (fs::path(state->paths.dataRoot) != fs::path(kiki::native::centralDataRoot())) {
        // Portable roots still migrate saved IC identities. That legacy path
        // must run on the UI thread so an open IC editor cannot save changes
        // between loading and committing the recovered player store. Preserve
        // its recovery-before-provisioning order, then publish the immutable
        // outcome through the same latest-request/error handoff as other work.
        const std::atomic<bool> cancel{false};
        try {
            auto prepared = preparation(cancel);
            state->selectedGamePreparation.request(
                [prepared = std::move(prepared)](const auto &) mutable {
                    return std::move(prepared);
                });
        } catch (...) {
            const auto error = std::current_exception();
            state->selectedGamePreparation.request(
                [error](const auto &) -> SelectedGamePreparationResult {
                    std::rethrow_exception(error);
                });
        }
    } else state->selectedGamePreparation.request(std::move(preparation));
    usePollTimerIntervalAppropriateForVisibleWork(state);
    return {};
}

// Retire the ROM before any preparation can try to open its save directory.
// Resume the original action only if it still refers to the same launch.
bool waitForRomStop(AppState *state, const std::function<void()> &resume) {
    if (!state->runtime->hostsSpike()) return false;
    const auto target = [state] {
        const auto *table = selectedSimpleTable(state);
        return table ? gamePreparationIdentity({table->directory, table->profileId,
            selectedTableFile(state, *table), selectedRomRoot(state, *table)}) : std::wstring();
    };
    const auto key = target();
    if (key.empty()) return false;
    const bool editor = state->workbench.vpxEditorLaunch;
    stopRuntime(state);
    if (!state->systemStopping) return refuseLaunchForSystemGame(state);
    state->afterRomStop = [state, target, key, editor, resume] {
        if (target() == key && editor == state->workbench.vpxEditorLaunch) resume();
    };
    return true;
}

bool waitForSelectedGamePreparation(AppState *state, std::function<void()> continuation) {
    if (!state) return false;
    if (waitForRomStop(state, continuation)) return true;
    // An action is an explicit retry, unlike the selection refresh performed
    // after every completion. Failed attempts must never resume a launch.
    if (!state->gamePreparationStatus.loading() && !state->gamePreparationStatus.error().empty())
        state->gamePreparationStatus.invalidate();
    synchronizeSelectedGameState(state, GameStateUse::Prepare);
    if (!state->gamePreparationStatus.loading()) return false;
    state->selectedGamePreparationContinuation = std::move(continuation);
    refreshRunInVpxAction(state);
    refreshRomAction(state);
    return true;
}

void finishSelectedGamePreparation(AppState *state) {
    GUITHREADINFO gui{};
    gui.cbSize = sizeof(gui);
    // A queued launch or tool action resumes only after the user closes the
    // foreground picker/menu, never from its nested modal message loop.
    if (!IsWindowEnabled(state->window) ||
        (GetGUIThreadInfo(0, &gui) && (gui.flags & GUI_INMENUMODE))) return;
    if (state->afterRomStop && !state->systemStopping) {
        auto resume = std::move(state->afterRomStop);
        state->afterRomStop = {};
        if (!state->closeAccepted && !state->closeDeadline && !state->teardownFailed) resume();
        return;
    }
    const auto resumeLaunch = [state] {
        auto continuation = std::move(state->selectedGamePreparationContinuation);
        state->selectedGamePreparationContinuation = {};
        // A background selection failure stays in the details panel. A launch
        // the user requested must report why it stopped instead of vanishing.
        const auto launchError = continuation ? state->gamePreparationStatus.error() : std::wstring();
        if (!state->gamePreparationStatus.canContinue()) continuation = {};
        refreshSimpleSelection(state);
        if (!launchError.empty()) kiki::native::notice::show(state->window, launchError.c_str(),
            L"Could not start the game", MB_OK | MB_ICONWARNING);
        else if (continuation) continuation();
    };
    std::unique_ptr<SelectedGamePreparationResult> result;
    try { result = state->selectedGamePreparation.take(); }
    catch (const std::exception &error) {
        state->gamePreparationStatus.finish(state->gamePreparationStatus.request(),
            L"Game data could not be prepared: " + kiki::native::wide(error.what()) +
            L"\r\nCorrect the problem, then refresh this game or retry the action.");
        appendStatus(state, state->gamePreparationStatus.error());
        resumeLaunch();
        return;
    }
    if (!result || !state->gamePreparationStatus.matches(result->request)) return;
    if (result->savesReady && !result->saveReview.options.empty()) {
        std::vector<kiki::native::choice::Item> choices;
        for (size_t index = 0; index < result->saveReview.options.size(); ++index) {
            const auto &option = result->saveReview.options[index];
            choices.push_back({static_cast<int>(index + 1), L"Continue with " + option.version + L" progress", option.summary});
        }
        const int picked = kiki::native::choice::show(state->window, L"Saved progress",
            L"Which save would you like to continue?",
            L"These versions contain conflicting player records. Choose the progress to continue. Recovery copies are kept, and the game handles its save format.",
            choices, 1, dialogTheme(state));
        if (picked <= 0 || static_cast<size_t>(picked) > choices.size()) {
            state->gamePreparationStatus.finish(result->request,
                L"Saved progress was not chosen. Retry the action or refresh this game to choose it before starting the ROM.");
            state->selectedGamePreparationContinuation = {};
            appendStatus(state, state->gamePreparationStatus.error());
            refreshSimpleSelection(state);
            return;
        }
        GamePreparationRequest request;
        const auto *table = selectedSimpleTable(state);
        if (!table) return;
        request.table = *table; request.paths = state->paths;
        request.runtimePath = state->probe.path;
        request.debugLogs = state->settings.debugLogs;
        request.tableFile = selectedTableFile(state, *table);
        request.romRoot = selectedRomRoot(state, *table);
        request.key = result->request;
        state->selectedGamePreparation.request([request, review = result->saveReview, picked](const auto &cancel) {
            std::wstring error;
            {
                const std::lock_guard<std::mutex> preparing(gamePreparationMutex());
                if (cancel.load()) return SelectedGamePreparationResult{};
                if (!kiki::native::detail::applySaveUpgradeChoice(review, static_cast<size_t>(picked - 1), &error)) {
                    SelectedGamePreparationResult failed;
                    failed.request = request.key; failed.error = error; return failed;
                }
            }
            return prepareSelectedGame(request, cancel);
        });
        return;
    }
    const bool failed = result->failed();
    state->gamePreparationStatus.finish(result->request, failed
        ? (result->error.empty() ? L"Game data could not be prepared." : result->error) +
            std::wstring(L"\r\nCheck the selected ROM and table settings, then refresh this game or retry the action.")
        : std::wstring());
    state->selectedGameStatePath = std::move(result->statePath);
    state->selectedGameProfileId = std::move(result->profileId);
    state->selectedGameToolSettings = std::move(result->toolSettings);
    for (const auto &[previous, recovered] : result->recoveredIdentities)
        if (state->workbench.viewerPlayerUuid == previous)
            state->workbench.viewerPlayerUuid = recovered;
    for (const auto &line : result->logLines) state->log.write(line);
    for (const auto &message : result->messages) appendStatus(state, message);
    if (failed) appendStatus(state, state->gamePreparationStatus.error());
    resumeLaunch();
}

namespace {

// Offline fallback for releases outside the selected runtime's inventory.
std::vector<kiki::native::rom_launch::RuntimeProfileCatalogEntry>
embeddedRuntimeProfileCatalog() {
    std::vector<kiki::native::rom_launch::RuntimeProfileCatalogEntry> catalog;
    for (const auto &image : kiki::native::stern::sdImageCatalog()) {
        const std::size_t separator = image.profileId.find(L'/');
        if (separator == std::wstring::npos) continue;
        bool known = false;
        for (const auto &entry : catalog)
            known |= entry.profileId == image.profileId;
        if (!known)
            catalog.push_back({image.profileId,
                               image.profileId.substr(separator + 1),
                               kiki::native::game_download::imageGameDirectory(image)});
    }
    return catalog;
}

}  // namespace

bool settingsFromRoot(const kiki::native::inspect::RootReport &root,
                      const kiki::native::TableEntry &table,
                      const PortablePaths &paths,
                      LaunchSettings *settings, const std::wstring &runtimePath) {
    const std::wstring installation = lowercase(
        kiki::native::wide(root.identity.gameId)) + L"-" +
        kiki::native::wide(root.identity.version);
    const std::wstring stateDirectory = table.standaloneExtractedRoot
        ? (fs::path(paths.dataRoot) / L"states" / installation).wstring()
        : kiki::native::joinPath(
              kiki::native::library_onboarding::plannedStorageDirectory(
                  table.directory, L"states", {}), installation);
    if (!kiki::native::rom_launch::prepareLaunchSettingsFromExtractedRoot(
            root, stateDirectory, settings))
        return false;
    if (root.kind == "native_system") return true;
    if (settings->spike2RomSet) {
        const auto id = native::rom_set::spike2ProfileGame(root.identity.titleDirectory, root.identity.gameId);
        settings->profileId = native::wide(id + "/" + root.identity.version);
        std::transform(settings->profileId.begin(), settings->profileId.end(),
                       settings->profileId.begin(), [](wchar_t c) { return std::towupper(c); });
        return true;
    }
    const auto profiles = native::runtimeMachineProfiles(runtimePath);
    // An image names its version loosely (a Spike 1 root says 1.17 for the
    // 1.17.0 profile). The state identity marker is written from this id
    // before the runtime resolves it, and the VPX plugin keys the state to
    // the canonical form, so resolve it here against the shipped profiles.
    // A set's game path is the set itself; its game folder is the title
    // directory its package index names.
    const auto directory = root.kind == "rom_set"
        ? kiki::native::wide(root.identity.titleDirectory)
        : fs::path(settings->gamePath).parent_path().filename().wstring();
    settings->profileId = kiki::native::rom_launch::resolveCanonicalRuntimeProfileId(
        settings->profileId, directory, *profiles);
    if (std::none_of(profiles->begin(), profiles->end(), [&](const auto &entry) {
            return entry.profileId == settings->profileId;
        }))
        settings->profileId = kiki::native::rom_launch::resolveCanonicalRuntimeProfileId(
            settings->profileId, directory, embeddedRuntimeProfileCatalog());
    return true;
}

bool selectGameTableFile(AppState *state, const kiki::native::TableEntry &requestedTable,
                         const std::wstring &requestedPath, bool manual, bool alwaysSwitch, bool normalize) {
    if (state->runtime->running() || state->remoteSession.running() || state->managedVpxProcess) return false;
    const auto table = requestedTable;
    const auto previousSettings = state->workbench;
    std::wstring path = requestedPath;
    kiki::native::workbench::TableFilenameChange rename;
    const auto target = kiki::native::workbench::TableFilenameChange::destination(fs::path(path));
    if (normalize && vpxTableFileInsideGameFolder(path, table.directory) && !samePath(path, target.wstring())) {
        bool match = state->workbench.tableFilenamePreference == L"always";
        if (state->workbench.tableFilenamePreference == L"ask") {
            const int picked = kiki::native::choice::show(state->window, L"Table filename",
                L"Match this table's filename to its game folder?",
                fs::path(path).filename().wstring() + L"\r\nNew: " + target.filename().wstring() +
                L"\r\n\r\nOriginal filename and embedded version are preserved. Replaced files receive dated backups. Change this later in Options > Files & downloads.",
                {{1, L"Rename this time", L"Ask again for the next table."},
                 {2, L"Always match folder names", L"Automatically rename future selected and downloaded tables, with dated backups."},
                 {3, L"Keep this filename", L"Ask again for the next table."},
                 {4, L"Keep original filenames; don't ask again", L"Disable automatic renaming."}},
                3, dialogTheme(state));
            if (!picked) return false;
            match = picked == 1 || picked == 2;
            if (picked == 2) state->workbench.tableFilenamePreference = L"always";
            if (picked == 4) state->workbench.tableFilenamePreference = L"never";
        }
        if (match) {
            try { rename.apply(fs::path(path), true); path = target.wstring(); }
            catch (const std::exception &error) {
                state->workbench = previousSettings;
                const auto message = kiki::native::wide(error.what()) + (rename.rollback() ? std::wstring() :
                    L"\r\nSome filenames could not be restored; inspect the game folder and Previous versions.");
                kiki::native::notice::show(state->window, message.c_str(), L"Table rename did not complete", MB_OK | MB_ICONWARNING);
                return false;
            }
        }
    }
    if (!prepareInstalledTableChoice(state, table, path)) {
        state->workbench = previousSettings;
        if (!rename.rollback()) appendStatus(state, L"Some filenames could not be restored. Inspect the game folder and Previous versions.");
        return false;
    }
    const std::wstring previous = selectedTableFile(state, table);
    const bool mayCarryKikiFiles = previous.empty() || table.integration == TableIntegration::Kiki;
    if (alwaysSwitch) {
        state->workbench.newerTablePreference = L"always";
        for (auto &saved : state->workbench.gameSelections) saved.ignoredNewerTable.clear();
    }
    auto *selection = gameSelection(state, table, true);
    const bool installing = manual && normalize && selection->tableFile.empty();
    selection->tableFile = path;
    // An explicit picker choice pins this game until the user restores the
    // global selection policy. New candidates never undo that choice.
    selection->manualTableSelection = manual;
    selection->ignoredNewerTable.clear();
    std::wstring error;
    if (!kiki::native::workbench::saveSettings(state->paths, state->workbench, &error)) {
        state->workbench = previousSettings;
        if (!rename.rollback()) error += L"\r\nSome filenames could not be restored. Inspect the game folder and Previous versions.";
        kiki::native::notice::show(state->window, error.c_str(), L"Could not save table choice",
                                  MB_OK | MB_ICONWARNING);
        return false;
    }
    rename.commit();
    state->integrationRequests.push_back(table.directory);
    refreshSelectedTableAvailability(state, true);
    state->pendingCompanionTableChange = mayCarryKikiFiles ? std::make_pair(previous, path)
        : std::pair<std::wstring, std::wstring>{};
    if (installing) queueInstalledTableLayout(state, path);
    else {
        state->tableIntegrationsCurrent = false;
        beginTableIntegrationScan(state);
    }
    return true;
}

void refreshSelectedGameTables(AppState *state) {
    const auto *table = selectedSimpleTable(state);
    if (!table || state->startupLoading || !libraryInventoryCanChange(state)) return;
    if (state->runtime->running() || state->remoteSession.running() || state->managedVpxProcess ||
        state->vpxSetupRunning.load()) return;
    const auto chosenTable = *table;
    const auto chosenPath = selectedTableFile(state, chosenTable);
    using native::choice::fileAction;
    using native::ui_style::setup::Mark;
    const auto &naming = state->workbench.tableFilenamePreference;
    const auto filenameRule = naming == L"always" ? L"Match folder names" :
                              naming == L"ask" ? L"Ask before renaming" : L"Keep original filenames";
    const auto filename = chosenPath.empty() ? L"No table selected" : fs::path(chosenPath).filename().wstring();
    const int action = native::choice::showFileChoices(state->window, L"Refresh game", L"Refresh game",
        chosenTable.title.empty() ? L"Choose what to refresh." : chosenTable.title,
        L"Current table    " + filename + L"\r\nAutomatic naming    " + filenameRule,
        {fileAction(1, Mark::Search, L"Check for a newer table", L"Look for newer VPX files in this game's folder."),
         fileAction(5, Mark::Folder, L"Apply DIF patch", L"Create and select a verified copy of the table."),
         fileAction(2, Mark::Folder, L"Match filename to folder", L"Review the new name and backups before renaming."),
         fileAction(3, Mark::Settings, L"Automatic filename settings", L"Choose how to name tables you select or download."),
         fileAction(4, Mark::Save, L"Review saved progress", L"Compare earlier saves and carry over compatible progress.")},
        1, dialogTheme(state));
    if (action == 5) return applyTableDif(state);
    if (action == 4) {
        synchronizeSelectedGameState(state, GameStateUse::ReviewSaves);
        return;
    }
    if (action == 3) {
        const int preference = kiki::native::choice::show(state->window, L"Automatic table filenames",
            L"When selecting or downloading a table", L"Applies to future table selections. No existing library files are renamed now. Also available in Options > Files & downloads.",
            {{1, L"Ask before renaming", L"Offer Rename once, Always, Keep once, or Never again."},
             {2, L"Always match folder names", L"Preserve original names and use dated backups for replaced files."},
             {3, L"Keep original filenames", L"No automatic renaming or prompts (default)."}},
            state->workbench.tableFilenamePreference == L"always" ? 2 : state->workbench.tableFilenamePreference == L"ask" ? 1 : 3,
            dialogTheme(state));
        if (!preference) return;
        const auto previous = state->workbench.tableFilenamePreference;
        state->workbench.tableFilenamePreference = preference == 1 ? L"ask" : preference == 2 ? L"always" : L"never";
        std::wstring error;
        if (!kiki::native::workbench::saveSettings(state->paths, state->workbench, &error)) {
            state->workbench.tableFilenamePreference = previous;
            appendStatus(state, L"Could not save filename preference: " + error);
        }
        return;
    }
    if (action == 2) {
        if (chosenPath.empty() || !vpxTableFileInsideGameFolder(chosenPath, chosenTable.directory)) return;
        using kiki::native::workbench::TableFilenameChange;
        const auto target = TableFilenameChange::destination(fs::path(chosenPath));
        if (samePath(chosenPath, target.wstring())) {
            kiki::native::notice::show(state->window, L"The selected table already matches its folder name.",
                L"Filename already matches", MB_OK | MB_ICONINFORMATION);
            return;
        }
        const auto detail = L"Original: " + fs::path(chosenPath).filename().wstring() +
            L"\r\nNew: " + target.filename().wstring() +
            L"\r\n\r\nThe VPX contents and embedded version stay unchanged. The original filename is saved beside it in an .original-name.txt file. "
            L"Matching table companions follow the rename. Any replaced files go into Previous versions in a dated folder; nothing is overwritten.";
        if (kiki::native::choice::show(state->window, L"Match filename to folder", L"Use this stable filename?",
                detail, {{1, L"Rename with dated backups", L"Keep replaced files and original version names."},
                         {2, L"Keep original filename", L"Make no changes."}}, 2, dialogTheme(state)) != 1) return;
        const auto *current = selectedSimpleTable(state);
        if (!current || !samePath(current->directory, chosenTable.directory) ||
            !samePath(selectedTableFile(state, *current), chosenPath) ||
            state->runtime->running() || state->remoteSession.running() || state->managedVpxProcess) return;
        TableFilenameChange change;
        try {
            change.apply(fs::path(chosenPath), true);
            if (!selectGameTableFile(state, chosenTable, target.wstring(), true, false, false)) {
                if (!change.rollback()) throw std::runtime_error("Could not restore all filenames; inspect the game folder and Previous versions before continuing");
                return;
            }
            change.commit();
            appendStatus(state, L"Table filename now matches its folder. Original filename saved beside the table." +
                (change.backup().empty() ? std::wstring() : L" Backup: " + change.backup().wstring()));
            refreshSimpleTables(state);
        } catch (const std::exception &error) {
            const bool restored = change.rollback();
            const auto message = kiki::native::wide(error.what()) + (restored ? std::wstring() :
                L"\r\nSome files could not be restored. Inspect this game's folder and Previous versions before continuing.");
            kiki::native::notice::show(state->window, message.c_str(), L"Table rename did not complete", MB_OK | MB_ICONWARNING);
        }
        return;
    }
    if (action != 1) return;
    table = selectedSimpleTable(state);
    if (!table || !samePath(table->directory, chosenTable.directory)) return;
    const auto directory = table->directory;
    state->gameTableRefreshDirectory = directory;
    state->gameTableRefresh.request([directory](const auto &) {
        return kiki::native::workbench::refreshGameTableFiles(directory);
    });
    EnableWindow(GetDlgItem(state->window, IdSimpleRefreshGame), FALSE);
    appendStatus(state, L"Checking this game's folder for newer tables...");
    usePollTimerIntervalAppropriateForVisibleWork(state);
}

void finishSelectedGameTableRefresh(AppState *state) {
    if (!libraryInventoryCanChange(state)) return;
    std::unique_ptr<std::vector<std::wstring>> files;
    try { files = state->gameTableRefresh.take(); }
    catch (const std::exception &error) {
        appendStatus(state, L"Could not refresh this game: " + kiki::native::wide(error.what()));
        EnableWindow(GetDlgItem(state->window, IdSimpleRefreshGame), TRUE);
        usePollTimerIntervalAppropriateForVisibleWork(state);
        return;
    }
    if (!files) return;
    EnableWindow(GetDlgItem(state->window, IdSimpleRefreshGame), TRUE);
    const auto directory = std::move(state->gameTableRefreshDirectory);
    // Keep newer per-game discoveries if an older whole-library scan is pending.
    if (state->libraryRefresh.busy()) state->refreshedGameTables[lowercase(directory)] = *files;
    for (auto &table : state->tables)
        if (samePath(table.directory, directory)) table.tableFiles = *files;
    const auto *selected = selectedSimpleTable(state);
    if (selected && samePath(selected->directory, directory)) {
        state->tableIntegrationsCurrent = false;
        checkForNewerTable(state, true);
        refreshSimpleSelection(state);
    }
    usePollTimerIntervalAppropriateForVisibleWork(state);
}

void checkForNewerTable(AppState *state, bool explicitRefresh) {
    if (state->checkingNewerTable || state->startupLoading || (!explicitRefresh && state->libraryRefresh.busy()) ||
        state->runtime->running() || state->remoteSession.running() || state->managedVpxProcess ||
        state->vpxSetupRunning.load() || !IsWindowEnabled(state->window) ||
        (!explicitRefresh && state->workbench.newerTablePreference == L"never")) return;
    const auto *table = selectedSimpleTable(state);
    if (!table) return;
    const auto *saved = gameSelection(state, *table, false);
    if (!explicitRefresh && ((saved && saved->manualTableSelection) || table->tableFiles.size() < 2)) return;
    const auto selected = selectedTableFile(state, *table);
    const auto candidate = kiki::native::workbench::findNewerTable(selected, table->tableFiles);
    if (!kiki::native::workbench::shouldOfferNewerTable(state->workbench.newerTablePreference,
            saved ? saved->ignoredNewerTable : std::wstring(), candidate,
            saved && saved->manualTableSelection, explicitRefresh)) {
        if (explicitRefresh) kiki::native::notice::show(state->window,
            L"No unambiguous newer VPX table was found in this game's folder. Use Get a table to browse downloads, or Choose table to select a file yourself.",
            L"Game refreshed", MB_OK | MB_ICONINFORMATION);
        return;
    }
    // Modal dialogs pump messages. Keep a value copy and guard against nested
    // refreshes; validate the selected game and file again before applying.
    const auto game = *table;
    state->checkingNewerTable = true;
    bool accept = !explicitRefresh && state->workbench.newerTablePreference == L"always";
    kiki::native::choice::Verification alwaysSwitch{
        L"Always switch to newer tables for all games", false};
    if (!accept) {
        const int picked = kiki::native::choice::show(state->window, L"Newer VPX table",
            L"Switch to the newer table for " + game.title + L"?",
            std::wstring(candidate.newerByCreation
                ? L"This file has a later creation date."
                : L"This file has a later last-modified date.") + L"\r\n\r\nCurrent: " +
                fs::path(selected).filename().wstring() + L"\r\nNewer: " +
                fs::path(candidate.path).filename().wstring() + L"\r\n\r\nFolder: " +
                fs::path(selected).parent_path().wstring() +
                L"\r\n\r\nChange this behavior in Options > Files & downloads.",
            {{1, L"Switch table", L"Use the newer file for this game."},
             {2, L"Keep current table", L"Do not ask again for this file unless it changes."}},
            2, dialogTheme(state), &alwaysSwitch);
        accept = picked == 1;
    }
    const auto *current = selectedSimpleTable(state);
    if (current && samePath(current->directory, game.directory) &&
        samePath(selectedTableFile(state, *current), selected) &&
        kiki::native::workbench::findNewerTable(selected, current->tableFiles).fingerprint == candidate.fingerprint) {
        if (accept) {
            if (selectGameTableFile(state, game, candidate.path, false, alwaysSwitch.checked))
                appendStatus(state, L"Selected newer VPX table: " + candidate.path);
        } else {
            const auto previousSettings = state->workbench;
            gameSelection(state, game, true)->ignoredNewerTable = candidate.fingerprint;
            std::wstring error;
            if (!kiki::native::workbench::saveSettings(state->paths, state->workbench, &error)) {
                state->workbench = previousSettings;
                appendStatus(state, L"Could not remember the declined table: " + error);
            }
        }
    }
    state->checkingNewerTable = false;
}

void restoreAutomaticTableSelection(AppState *state) {
    const auto *table = selectedSimpleTable(state);
    if (!table) return;
    if (state->runtime->running() || state->remoteSession.running() || state->managedVpxProcess) {
        kiki::native::notice::show(state->window, L"Stop the game before changing table selection.",
                                  L"Game is running", MB_OK | MB_ICONINFORMATION);
        return;
    }
    const auto previousSettings = state->workbench;
    auto *selection = gameSelection(state, *table, true);
    selection->manualTableSelection = false;
    selection->ignoredNewerTable.clear();
    std::wstring error;
    if (!kiki::native::workbench::saveSettings(state->paths, state->workbench, &error)) {
        state->workbench = previousSettings;
        kiki::native::notice::show(state->window, error.c_str(), L"Could not save table selection mode",
                                  MB_OK | MB_ICONWARNING);
        return;
    }
    checkForNewerTable(state);
    refreshSimpleSelection(state);
}

bool chooseTableFileForSelected(AppState *state) {
    const auto *table = selectedSimpleTable(state);
    if (!table) return false;
    const std::wstring path = choosePath(
        state->window, false, L"Choose this game's VPX table file",
        vpxTablePicker(kiki::native::nearby::folder({table->directory})));
    if (path.empty()) return false;
    if (!kiki::native::regularFile(path) ||
        !vpxTableFileInsideGameFolder(path, table->directory)) {
        kiki::native::notice::show(state->window,
                    L"Choose a .vpx table file stored inside this game's folder.",
                    L"Choose this table's VPX file",
                    MB_OK | MB_ICONWARNING);
        return false;
    }
    return selectGameTableFile(state, *table, path, true);
}

bool chooseRomRootForSelected(AppState *state) {
    const auto *table = selectedSimpleTable(state);
    return table && selectedTableUsesKiki(state) && chooseRomRootForTable(state, *table);
}

bool samePath(const std::wstring &left, const std::wstring &right) {
    return _wcsicmp(fs::path(left).lexically_normal().c_str(),
                    fs::path(right).lexically_normal().c_str()) == 0;
}

bool registerTableDirectory(AppState *state, const std::wstring &directory) {
    if (!state || directory.empty()) return false;
    if (!kiki::native::workbench::addTableDirectory(
            &state->workbench, directory))
        return false;
    kiki::native::workbench::saveSettings(
        state->paths, state->workbench, nullptr);
    return true;
}

bool selectTableDirectory(AppState *state, const std::wstring &directory) {
    if (!state) return false;
    HWND gallery = GetDlgItem(state->window, IdSimpleTableList);
    for (size_t index = 0; index < state->tables.size(); ++index) {
        if (!samePath(state->tables[index].directory, directory)) continue;
        SendMessageW(gallery, LB_SETCURSEL, index, 0);
        if (state->libraryRefresh.busy()) state->libraryRefreshSelection = directory;
        refreshSimpleSelection(state);
        return true;
    }
    if (state->libraryRefresh.busy()) state->libraryRefreshSelection = directory;
    return false;
}

static kiki::native::game_readiness::State configuredGame(
    AppState *state, const kiki::native::TableEntry &table) {
    return configuredRoutes(selectedRomRoot(state, table), selectedTableFile(state, table));
}

void refreshTableReadiness(AppState *state) {
    state->gameReadiness.resize(state->tables.size());
    for (size_t i = 0; i < state->tables.size(); ++i)
        state->gameReadiness[i] = configuredGame(state, state->tables[i]);
}

void refreshSelectedTableReadiness(AppState *state) {
    const int selected = selectedSimpleTableIndex(state);
    if (selected < 0) return;
    state->gameReadiness.resize(state->tables.size());
    state->gameReadiness[selected] = configuredGame(state, state->tables[selected]);
}

}  // namespace kiki::gadget_app
