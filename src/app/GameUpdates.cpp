#include "KikiGadgetOperations.h"
#include "GameUpdates.h"
#include "DiscoveryDialog.h"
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

// A manual check follows the exact table selected when the menu opened.
// A folder may contain multiple VPX files for different releases.
struct TableCheck final : discovery::Dialog {
    AppState *app = nullptr;
    std::wstring directory, file;
    AvailableUpdates updates;
    bool review = false;

    void create() override {
        add(L"BUTTON", L"Review updates", WS_TABSTOP, Search);
        EnableWindow(control(Search), FALSE);
        status(L"Checking the selected table for updates...");
    }
    HWND initialFocus() const override { return control(Close); }
    void layout() override {
        RECT bounds{};
        GetClientRect(window, &bounds);
        const int width = MulDiv(bounds.right, 96, GetDpiForWindow(window));
        const int height = MulDiv(bounds.bottom, 96, GetDpiForWindow(window));
        place(Close, width - 106, 10, 82, 34);
        place(Status, 24, 68, width - 48, height - 138);
        place(Search, width - 224, height - 58, 200, 36);
    }
    void idle() override {
        if (app->tableUpdateCheck.busy()) return;
        KillTimer(window, 1);
        const auto &result = app->lastTableUpdate;
        if (!app->sharedAccess || !result || !samePath(directory, result->directory) ||
            !samePath(file, result->file)) {
            status(L"The selected table could not be checked. Please try again.");
            return;
        }
        updates = result->updates;
        std::wstring detail;
        if (!updates.offers.empty()) {
            detail = L"Matching table updates found.";
            const auto label = L"Review updates (" + std::to_wstring(updates.offers.size()) + L")";
            SetWindowTextW(control(Search), label.c_str());
            EnableWindow(control(Search), TRUE);
        }
        for (const auto &message : updates.messages) {
            if (!detail.empty()) detail += L"\r\n";
            detail += message;
        }
        status(detail.empty() ? L"No matching table updates found." : detail);
    }
    void command(int id, int notification) override {
        if (id != Search || notification != BN_CLICKED || updates.offers.empty()) return;
        review = true;
        DestroyWindow(window);
    }
};
} // namespace

void showSelectedTableUpdates(AppState *state) {
    if (!state->sharedAccess || !canCheckGameFiles(state)) return;
    const auto *table = selectedSimpleTable(state);
    if (!table) return;
    TableCheck check;
    check.app = state;
    check.directory = table->directory;
    check.file = selectedTableFile(state, *table);
    if (check.file.empty() || !checkSelectedTableUpdates(state, true)) return;
    check.title = L"Table updates";
    check.show(state->window, state->workbench.launchpadPalette, 560, 236);
    if (!check.review || !state->sharedAccess || !canCheckGameFiles(state)) return;
    table = selectedSimpleTable(state);
    if (!table || !samePath(table->directory, check.directory) ||
        !samePath(selectedTableFile(state, *table), check.file)) return;
    reviewGameUpdates(state, check.directory, check.updates.offers);
}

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
