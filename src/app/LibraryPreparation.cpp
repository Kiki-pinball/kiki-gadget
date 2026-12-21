#include "KikiGadgetOperations.h"
#include "GamePreparationMutex.h"
#include "modules/launchpad/achievements/AchievementLibrary.h"
#include "modules/runtime/host/RuntimeHostDetail.h"
#include "platform/windows/CentralDataRoot.h"

namespace kiki::gadget_app {

void beginLibraryPreparation(AppState *state) {
    auto contextWork = captureLibraryContext(state);
    const auto paths = state->paths;
    state->libraryPreparation.request([contextWork = std::move(contextWork), paths](const auto &cancel) {
        std::vector<std::wstring> errors, statePaths;
        const auto context = contextWork(cancel);
        const auto playerStore = (fs::path(paths.configDirectory) / L"insider-connected-players.json").wstring();
        kiki::native::achievements::Library library;
        library.useBundledCatalogues();
        library.setDataRoot(paths.dataRoot);
        std::wstring error;
        const bool ready = library.initialize({}, GetModuleHandleW(nullptr), &error);
        if (!ready) errors.push_back(error);
        for (const auto &game : context.games) {
            if (cancel.load()) return errors;
            const std::lock_guard<std::mutex> preparing(gamePreparationMutex());
            if (cancel.load()) return errors;
            if (game.statePath.empty() || game.profile.empty() || game.imagePath.empty()) continue;
            if (std::find(statePaths.begin(), statePaths.end(), game.statePath) != statePaths.end()) continue;
            statePaths.push_back(game.statePath);
            if (!game.tableFile.empty()) {
                const auto existing = kiki::native::managed_vpx::existingTableStatePaths(game.tableFile, game.profile, &error);
                if (!error.empty()) errors.push_back(error);
                for (const auto &path : existing)
                    if (!kiki::native::detail::reconnectCentralGameData(path, paths.dataRoot, &error)) errors.push_back(error);
            }
            if (!game.imagePath.empty() && !kiki::native::detail::prepareGameStateForLaunch(
                    game.imagePath, game.statePath, game.profile, &error)) {
                errors.push_back(L"Required runtime files could not be prepared: " + error);
                continue;
            }
            if (!kiki::native::achievements::prepareHighScores(game.statePath, fs::path(paths.dataRoot) / L"high-scores", &error))
                errors.push_back(error);
            if (!kiki::native::achievements::prepareAchievementHistory(game.profile, game.statePath,
                    fs::path(paths.dataRoot) / L"achievement-history", &error)) errors.push_back(error);
            if (ready && !library.provisionForGame(game.profile, game.statePath, &error)) errors.push_back(error);
            if (!kiki::native::detail::provisionInsiderAvatars(GetModuleHandleW(nullptr),
                    game.statePath, nullptr, &error, paths.dataRoot)) errors.push_back(error);
            if (fs::is_directory(fs::path(game.statePath) / L"data") &&
                fs::is_directory(fs::path(game.statePath) / L"connectivity") &&
                fs::is_directory(fs::path(game.statePath) / L"tmp") &&
                fs::is_directory(fs::path(game.statePath) / L"var/tmp") &&
                !kiki::native::detail::configureSharedPlayerStore(game.statePath, playerStore, &error)) errors.push_back(error);
        }
        // Preserve the legacy portable-store recovery contract. The central
        // installation deliberately does not import identities from tables.
        if (!cancel.load() && fs::path(paths.dataRoot) != fs::path(kiki::native::centralDataRoot()) &&
            fs::is_regular_file(playerStore)) {
            const std::lock_guard<std::mutex> preparing(gamePreparationMutex());
            if (cancel.load()) return errors;
            kiki::native::ic::PlayerStore players;
            std::vector<kiki::native::ic::SavedIdentityRecovery> recoveries;
            if (!players.load(playerStore, &error) ||
                !kiki::native::ic::findSavedIdentityRecoveries(players, statePaths, &recoveries, &error)) errors.push_back(error);
            else if (!recoveries.empty()) {
                std::wstring backup;
                if (!kiki::native::ic::applySavedIdentityRecoveries(&players, playerStore,
                        (fs::path(paths.backupDirectory) / L"insider-connected-players-before-identity-recovery.json").wstring(),
                        statePaths, recoveries, &backup, &error)) errors.push_back(error);
            }
        }
        return errors;
    });
}

void finishLibraryPreparation(AppState *state) {
    try {
        if (auto errors = state->libraryPreparation.take()) {
            for (const auto &error : *errors) if (!error.empty()) appendStatus(state, error);
            if (state->launchpadPage != LaunchpadPage::Games) state->achievements.refresh();
        }
    } catch (const std::exception &) {
        appendStatus(state, L"Some library progress could not be prepared. Select the affected game to retry its setup.");
    }
}

} // namespace kiki::gadget_app
