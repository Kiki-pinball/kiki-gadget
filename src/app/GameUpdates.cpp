#include "KikiGadgetOperations.h"
#include "GameUpdates.h"
#include "modules/game_import/stern_download_window/SternDownloadWindow.h"

namespace kiki::gadget_app {
bool gameUpdateBusy(AppState *state) {
    return state->runtime->running() || state->remoteSession.running() || state->managedVpxProcess ||
        state->romStart.busy() || state->vpxSaveSnapshot.busy() || state->vpxLaunchPreparation.busy() ||
        state->extractionRunning || state->updateWorkRunning || state->vpxSetupRunning ||
        native::stern_download_window::sternDownloadInProgress();
}

namespace {
bool canCheckGameFiles(AppState *state) {
    if (!gameUpdateBusy(state)) return true;
    native::notice::show(state->window, L"Finish the running game, download or installation first.",
                         L"Game files and setup", MB_OK | MB_ICONINFORMATION);
    return false;
}
} // namespace

void showSelectedRomVersions(AppState *state) {
    if (!canCheckGameFiles(state)) return;
    const auto *table = selectedSimpleTable(state);
    if (!table) return;
    const auto directory = table->directory;
    const auto profile = selectedTableProfileId(state, *table);
    auto gameId = profile.substr(0, profile.find(L'/'));
    const auto root = selectedRomRoot(state, *table);
    if (!root.empty()) {
        const auto &identity = inspectRootForListing(state, root).identity;
        if (!identity.gameId.empty()) gameId = native::wide(identity.gameId);
    }
    if (gameId.empty()) beginSternDownload(state);
    else downloadGameVersions(state, directory, gameId);
}
} // namespace kiki::gadget_app
