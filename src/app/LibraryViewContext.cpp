#include "KikiGadgetOperations.h"
#include "modules/launchpad/PlayerSelection.h"
#include "modules/launchpad/scores/ScoreSources.h"

namespace kiki::gadget_app {

kiki::native::achievements::ContextWork captureLibraryContext(
    AppState *state, std::function<void(const std::string &)> selectPlayer, bool includeGames, bool includePlayers,
    bool includeHistoricalScores) {
    struct Source {
        kiki::native::TableEntry table;
        std::wstring file, root;
    };
    std::vector<Source> sources;
    if (includeGames) for (const auto &table : state->tables) {
        if (table.integration != TableIntegration::Kiki) continue;
        const auto *selection = gameSelection(state, table, false);
        sources.push_back({table, selection ? selection->tableFile : std::wstring(),
            selection && !selection->romRoot.empty() ? selection->romRoot :
                table.extractedRomRoots.size() == 1 ? table.extractedRomRoots.front() : std::wstring()});
    }
    kiki::native::achievements::ViewerContext initial;
    initial.historyRoot = (fs::path(state->paths.dataRoot) / L"achievement-history").wstring();
    initial.selectedPlayer = state->workbench.viewerPlayerUuid;
    initial.selectPlayer = std::move(selectPlayer); // Invoked only by the UI after publication.
    for (const auto &game : state->discoveredGames)
        initial.games.push_back({game.settings.profileId, game.settings.statePath});
    if (!state->settings.statePath.empty())
        initial.games.push_back({state->settings.profileId, state->settings.statePath});
    return [sources = std::move(sources), context = std::move(initial), paths = state->paths, runtime = state->probe.path, includePlayers,
            includeHistoricalScores](const std::atomic<bool> &cancel) mutable {
        if(includePlayers) {
        kiki::native::ic::PlayerStore players;
        std::wstring error;
        if (!players.load((fs::path(paths.configDirectory) / L"insider-connected-players.json").wstring(), &error)
            && !error.empty()) throw std::runtime_error("Player identities could not be read.");
        std::vector<std::string> identities;
        for (const auto &player : players.players()) {
            const auto identity = kiki::native::ic::identityOf(player);
            context.players.push_back({identity.uuid, kiki::native::wide(identity.name)});
            identities.push_back(identity.uuid);
        }
        if (const auto *active = players.activePlayer())
            context.activePlayer = kiki::native::ic::identityOf(*active).uuid;
        context.selectedPlayer = kiki::native::launchpad::resolvePlayerSelection(
            context.selectedPlayer, identities, context.activePlayer);
        }
        std::vector<kiki::native::achievements::GameProgressSource> games;
        const auto profiles = kiki::native::runtimeMachineProfiles(sources.empty() ? std::wstring() : runtime);
        for (const auto &source : sources) {
            if (cancel.load()) return context;
            const auto file = kiki::native::regularFile(source.file) ? source.file : std::wstring();
            auto profile = kiki::native::managed_vpx::resolvedTableProfileId(file, source.table.profileId);
            LaunchSettings rootSettings;
            if ((profile.empty() || file.empty()) && !source.root.empty()) {
                if (settingsFromRoot(kiki::native::inspect::inspectRoot(source.root), source.table, paths, &rootSettings, *profiles) && profile.empty())
                    profile = rootSettings.profileId;
            }
            auto path = kiki::native::managed_vpx::resolvedTableStatePath(file, profile);
            if (path.empty() && !rootSettings.statePath.empty()) path = rootSettings.statePath;
            const auto slash = profile.find(L'/');
            if (path.empty() && slash != std::wstring::npos)
                path = (fs::path(kiki::native::library_onboarding::tableStatesDirectory(source.table.directory)) /
                    (lowercase(profile.substr(0, slash)) + L"-" + profile.substr(slash + 1))).wstring();
            if (!path.empty()) games.push_back({profile, path,
                file.empty() ? source.root : kiki::native::managed_vpx::resolvedTableImagePath(file, profile, *profiles), file});
        }
        games.insert(games.end(), context.games.begin(), context.games.end());
        if(includeHistoricalScores) {
            std::vector<kiki::native::scores::HistorySource> known;
            for(const auto &game:games)known.push_back({kiki::native::utf8(game.profile),game.statePath});
            std::vector<fs::path> stateRoots{fs::path(paths.dataRoot)/L"states"};
            for(const auto &source:sources)
                stateRoots.emplace_back(kiki::native::library_onboarding::tableStatesDirectory(source.table.directory));
            const auto historical=kiki::native::scores::discoverHistorySources(known,stateRoots,cancel);
            for(const auto &source:historical) {
                const auto existing=std::find_if(known.begin(),known.end(),[&](const auto &item) {
                    return lowercase(item.state.lexically_normal().wstring())==lowercase(source.state.lexically_normal().wstring());
                });
                if(existing==known.end())games.push_back({kiki::native::wide(source.profile),source.state.wstring()});
            }
        }
        context.games = std::move(games);
        return context;
    };
}

} // namespace kiki::gadget_app
