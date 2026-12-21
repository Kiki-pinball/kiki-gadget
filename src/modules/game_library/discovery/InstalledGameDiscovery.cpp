#include "GameDiscovery.h"

#include "GameDiscoveryFilesystem.h"
#include "modules/game_library/onboarding/LibraryOnboarding.h"

#include <algorithm>
#include <set>

namespace kiki::native {
namespace detail = game_discovery_detail;
namespace {

DiscoveredGame inspectTable(const std::wstring &tableDirectory,
                            const std::wstring &ini) {
    DiscoveredGame game;
    const std::wstring profile = detail::iniValue(ini, L"ProfileId");
    std::wstring gameId = detail::iniValue(ini, L"GameId");
    if (profile.empty() || gameId.empty()) return game;
    constexpr wchar_t pinmamePrefix[] = L"pinmame::";
    if (detail::lower(gameId).rfind(pinmamePrefix, 0) == 0)
        gameId = gameId.substr(std::size(pinmamePrefix) - 1);
    const size_t slash = profile.find(L'/');
    if (gameId.empty() || slash == std::wstring::npos ||
        slash + 1 >= profile.size())
        return game;
    const std::wstring version = profile.substr(slash + 1);
    const std::wstring installation = detail::lower(gameId) + L"-" + version;
    const std::wstring image = joinPath(
        library_onboarding::tableImagesDirectory(tableDirectory), installation);
    const std::wstring state = joinPath(
        library_onboarding::tableStatesDirectory(tableDirectory), installation);
    const std::wstring executable = joinPath(
        joinPath(joinPath(image, L"games"), detail::lower(gameId)), L"game");
    if (!regularFile(executable) || !directoryExists(image)) return game;

    game.label = profile + L" - " + detail::fileNameOf(tableDirectory);
    game.tableIni = ini;
    game.settings.gamePath = executable;
    game.settings.sysrootPath = image;
    game.settings.statePath = state;
    game.settings.profileId = profile;
    return game;
}

void sortByLabel(std::vector<DiscoveredGame> *games) {
    std::sort(games->begin(), games->end(),
              [](const DiscoveredGame &left, const DiscoveredGame &right) {
                  return detail::lower(left.label) < detail::lower(right.label);
              });
}

}  // namespace

std::vector<std::wstring> candidateTablesDirectories(
    const PortablePaths &paths) {
    std::vector<std::wstring> result;
    std::set<std::wstring> seen;
    detail::appendUnique(&result, &seen, detail::environment(L"KIKI_TABLES_DIR"));
    detail::appendUnique(&result, &seen,
                         detail::environment(L"VPINBALL_TABLES_DIR"));
    std::wstring current = paths.applicationDirectory;
    for (int depth = 0; depth < 6; ++depth) {
        detail::appendUnique(&result, &seen, joinPath(current, L"Tables"));
        const std::wstring parent = directoryOf(current);
        if (parent == current || parent == L".") break;
        current = parent;
    }
    return result;
}

std::vector<DiscoveredGame> discoverTableGames(const PortablePaths &paths,
                                                SessionLog *log) {
    std::vector<DiscoveredGame> result;
    std::set<std::wstring> seen;
    for (const std::wstring &tables : candidateTablesDirectories(paths)) {
        if (log) log->write(L"[library] scanning " + tables);
        for (const std::wstring &table : detail::childDirectories(tables)) {
            for (const std::wstring &ini : detail::iniFiles(table)) {
                DiscoveredGame game = inspectTable(table, ini);
                if (game.settings.gamePath.empty()) continue;
                const std::wstring identity = detail::lower(game.settings.gamePath);
                if (!seen.insert(identity).second) continue;
                if (log)
                    log->write(L"[library] found " + game.label + L" at " +
                               game.settings.sysrootPath);
                result.push_back(std::move(game));
            }
        }
    }
    sortByLabel(&result);
    return result;
}

}  // namespace kiki::native
