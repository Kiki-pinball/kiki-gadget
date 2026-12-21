#include "KikiGadgetOperations.h"
#include "GameUpdates.h"
#include "modules/game_import/stern_download/SternDownloadPlan.h"
#include "../modules/game_import/stern_download_window/SternDownloadWindow.h"
#include "LibraryArtwork.h"
#include <optional>

namespace kiki::gadget_app {
namespace {

namespace stern_download_window = kiki::native::stern_download_window;

// A downloaded archive and a runnable installation are different actions.
// Prefer the selected folder if it identifies one unambiguous installation.
std::optional<InstalledRom> findInstalledRom(AppState *state, const std::wstring &profile) {
    const auto *selected = selectedSimpleTable(state);
    std::optional<InstalledRom> only, current;
    bool multiple = false, ambiguous = false;
    for (const auto &entry : state->libraryProfiles.installations) {
        if (profile.empty() || _wcsicmp(entry.profile.c_str(), profile.c_str()) != 0) continue;
        if (only && (!samePath(only->directory, entry.directory) || !samePath(only->root, entry.root)))
            multiple = true;
        only = entry;
        if (!selected || !samePath(selected->directory, entry.directory)) continue;
        if (current && !samePath(current->root, entry.root)) ambiguous = true;
        current = entry;
    }
    if (current && !ambiguous) return current;
    return multiple ? std::nullopt : only;
}

bool finishInstalledRom(AppState *state, const std::wstring &profile) {
    if (gameUpdateBusy(state) || state->libraryRefresh.busy() || state->closeDeadline) return false;
    const auto before = findInstalledRom(state, profile);
    if (!before) return false;
    const auto *selected = selectedSimpleTable(state);
    const auto previous = selected ? selected->directory : std::wstring{};
    refreshSimpleTables(state, [state, before, previous] {
        if (gameUpdateBusy(state) || state->closeDeadline) return;
        const auto *current = selectedSimpleTable(state);
        if (!previous.empty() && (!current || !samePath(current->directory, previous))) return;
        const auto after = findInstalledRom(state, before->profile);
        if (!after || !samePath(before->directory, after->directory) || !samePath(before->root, after->root) ||
            state->libraryProfiles.path != state->probe.path || !selectTableDirectory(state, after->directory)) {
            appendStatus(state, L"The installation changed. Select its game folder to check setup.");
            return;
        }
        refreshSimpleSelection(state);
        const auto *table = selectedSimpleTable(state);
        const auto entry = state->inspectedRoots.find(libraryArtworkKey(after->root));
        if (!table || !samePath(table->directory, after->directory) ||
            entry == state->inspectedRoots.end() || table->integration != TableIntegration::Kiki) {
            appendStatus(state, L"Check the selected game and its table integration before continuing.");
            return;
        }
        if (!samePath(selectedRomRoot(state, *table), after->root)) {
            offerImportedRomVersion(state, after->directory, entry->second);
            return;
        }
        setupSelectedGame(state);
    });
    return true;
}

void showDownloadWindow(AppState *state, const std::wstring &directory = {}, const std::wstring &gameId = {}) {
    stern_download_window::SternDownloadContext context;
    context.updateGameId = gameId;
    context.launchpadPalette = state->workbench.launchpadPalette;
    context.paths = &state->paths;
    context.runtimeLibraryPath = state->probe.path;
    context.libraryRoot = kiki::native::stern_download::downloadRoot(storageParent(state, L"images"),
        state->setupSelections.selectedTablesDirectory, state->paths.cacheDirectory);
    if (directory.empty() && gameId.empty() && state->libraryProfiles.path == state->probe.path) {
        for (const auto &entry : state->libraryProfiles.installations)
            context.installedProfiles.push_back(entry.profile);
        context.onInstalledGame = [state](const auto &profile) { return finishInstalledRom(state, profile); };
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
