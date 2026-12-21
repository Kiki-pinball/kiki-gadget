#include "KikiGadgetOperations.h"
#include "GameUpdates.h"
#include "modules/game_import/stern_download/SternDownloadPlan.h"
#include "../modules/game_import/stern_download_window/SternDownloadWindow.h"
#include <set>

namespace kiki::gadget_app {
namespace {

namespace stern_download_window = kiki::native::stern_download_window;

void showDownloadWindow(AppState *state, const std::wstring &directory = {}, const std::wstring &gameId = {}) {
    stern_download_window::SternDownloadContext context;
    context.updateGameId = gameId;
    context.launchpadPalette = state->workbench.launchpadPalette;
    context.paths = &state->paths;
    context.runtimeLibraryPath = state->probe.path;
    context.libraryRoot = kiki::native::stern_download::downloadRoot(storageParent(state, L"images"),
        state->setupSelections.selectedTablesDirectory, state->paths.cacheDirectory);
    std::set<std::wstring> inspected;
    for (const auto &table : state->tables) {
        auto roots = table.extractedRomRoots;
        roots.push_back(selectedRomRoot(state, table));
        for (const auto &path : roots) {
            if (path.empty() || !inspected.insert(path).second) continue;
            const auto root = inspectRootForListing(state, path);
            if (root.layoutStatus == "complete" && !root.identity.gameId.empty() && !root.identity.version.empty())
                context.installedReleases.emplace_back(kiki::native::wide(root.identity.gameId),
                    kiki::native::wide(root.identity.version));
        }
    }
    context.reportStatus = [state](const std::wstring &text) {
        appendStatus(state, text);
    };
    context.onArchiveReady = [state, directory](const std::wstring &archive,
                                     const std::wstring &displayName,
                                     const std::wstring &landingLeaf) {
        state->log.write(L"[stern-download] verified " + archive);
        if (!directory.empty()) {
            const auto *selected = selectedSimpleTable(state);
            if (!selected || !samePath(selected->directory, directory) || gameUpdateBusy(state)) {
                native::notice::show(state->window, L"The download is ready. Select the original game and finish any running work before installing it.",
                    L"Game update paused", MB_OK | MB_ICONINFORMATION);
                return false;
            }
        }
        const auto *table = selectedSimpleTable(state);
        // A standalone ROM root is immutable. Its next version needs a table workspace.
        if (directory.empty() || (table && table->standaloneExtractedRoot))
            beginArchiveImport(state, archive, {displayName, landingLeaf});
        else
            importGameVersion(state, archive, {displayName, landingLeaf}, directory);
        return true;
    };
    stern_download_window::showSternDownloadWindow(
        state->window, GetModuleHandleW(nullptr), context);
}

}  // namespace

void downloadGameVersions(AppState *state, const std::wstring &directory, const std::wstring &gameId) {
    if (directory.empty() || gameId.empty()) return;
    showDownloadWindow(state, directory, gameId);
}

void beginSternDownload(AppState *state) {
    if (!state) return;
    if (state->extractionRunning.load()) {
        const bool installing = state->extractionInstallsRomSet;
        kiki::native::notice::show(
            state->window,
            installing
                ? L"Wait for the current installation to finish before starting a download."
                : L"Wait for the current extraction to finish before starting a download.",
            installing ? L"Installation in progress" : L"Extraction in progress",
            MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (chooseStorageDefaults(state, true)) showDownloadWindow(state);
}

}  // namespace kiki::gadget_app
