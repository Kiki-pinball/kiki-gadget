#include "KikiGadgetOperations.h"

namespace kiki::gadget_app {

void refreshGameRoots(AppState *state) {
    kiki::native::workbench::saveSettings(state->paths, state->workbench, nullptr);
    std::vector<kiki::native::inspect::RootReport> roots;
    if (kiki::native::directoryExists(state->settings.sysrootPath))
        roots.push_back(kiki::native::inspect::inspectRoot(
            state->settings.sysrootPath));
    if (!state->workbench.libraryRoot.empty()) {
        const auto library = kiki::native::inspect::inspectLibrary(
            state->workbench.libraryRoot, 3);
        for (const auto &root : library.roots) {
            const auto duplicate = std::find_if(
                roots.begin(), roots.end(), [&](const auto &candidate) {
                    return _wcsicmp(candidate.path.c_str(), root.path.c_str()) == 0;
                });
            if (duplicate == roots.end()) roots.push_back(root);
        }
        if (!library.error.empty()) appendStatus(state, kiki::native::wide(library.error));
    }
    state->discoveredGames =
        kiki::native::discoverTableGames(state->paths, &state->log);
    for (const auto &game : state->discoveredGames) {
        auto root = kiki::native::inspect::inspectRoot(game.settings.sysrootPath);
        const auto duplicate = std::find_if(
            roots.begin(), roots.end(), [&](const auto &candidate) {
                return _wcsicmp(candidate.path.c_str(), root.path.c_str()) == 0;
            });
        if (duplicate == roots.end()) roots.push_back(std::move(root));
    }
    std::sort(roots.begin(), roots.end(), [](const auto &left, const auto &right) {
        return _wcsicmp(rootDisplayName(left).c_str(), rootDisplayName(right).c_str()) < 0;
    });
    state->gameRoots = std::move(roots);
    appendStatus(state, L"Game-root scan found " +
                            std::to_wstring(state->gameRoots.size()) + L" root(s).");
}

void refreshRuntimeReadiness(AppState *state) {
    state->probe = kiki::native::probeRuntime(state->paths,
        state->setupSelections.selectedRuntimeLibrary,
        state->setupSelections.selectedVpxExecutable);
    if (state->gameRoots.empty()) refreshGameRoots(state);
}

}  // namespace kiki::gadget_app
