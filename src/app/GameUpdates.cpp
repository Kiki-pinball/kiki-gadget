#include "KikiGadgetOperations.h"
#include "GameUpdates.h"
#include "UpdatePreviewWindow.h"
#include "modules/download_accounts/SharedLibraryAccess.h"
#include "DiscoveryDialog.h"
#include "modules/game_import/stern_download_window/SternDownloadWindow.h"
#include "modules/runtime/packages/SystemDelivery.h"
#include "modules/runtime/packages/NativeLaunchComponents.h"
#include "modules/runtime/packages/NativeBackendUpdate.h"
#include "modules/runtime/packages/SystemDefinitions.h"
#include "modules/runtime/packages/SystemTableSetup.h"
#include "modules/updates/availability/GameUpdateActions.h"

namespace kiki::gadget_app {
bool gameUpdateBusy(AppState *state) {
    return state->runtime->running() || state->remoteSession.running() || state->managedVpxProcess ||
        state->romStart.busy() || state->vpxSaveSnapshot.busy() || state->vpxLaunchPreparation.busy() ||
        state->extractionRunning || state->updateWorkRunning || state->vpxSetupRunning ||
        native::stern_download_window::sternDownloadInProgress();
}

namespace {
using namespace native::game_updates;
namespace systems = native::systems;

struct GameDialog final : discovery::Dialog {
    AppState *app = nullptr;
    std::vector<Option> options;
    std::wstring heading, gameRoot, dataRoot, detail, directory, file, feedUrl;
    std::filesystem::path systemsRoot;
    AvailableUpdates updates;
    bool registered = false, prepared = false, waitingForTable = false;
    std::optional<Action> chosen;
    static constexpr int GameName = 9200;
    static int button(size_t i) { return i ? Search + 10 + int(i) : Search; }

    void create() override {
        add(L"STATIC", heading.c_str(), SS_LEFT | SS_ENDELLIPSIS | SS_NOPREFIX, GameName);
        for (size_t i = 0; i < options.size(); ++i)
            add(L"BUTTON", options[i].label, WS_TABSTOP, button(i));
        waitingForTable = app->sharedAccess && app->tableUpdateCheck.busy();
        refreshReview();
    }
    void refreshReview() {
        for (size_t i = 0; i < options.size(); ++i) {
            if (options[i].action == Action::Check)
                EnableWindow(control(button(i)), app->sharedAccess && !waitingForTable && !file.empty());
            if (options[i].action != Action::Review) continue;
            EnableWindow(control(button(i)), app->sharedAccess && !updates.offers.empty());
            const auto label = L"Review updates (" + std::to_wstring(updates.offers.size()) + L")";
            SetWindowTextW(control(button(i)), label.c_str());
        }
        status(waitingForTable ? L"Checking the selected table for updates..." : detail);
    }
    void idle() override {
        if (busy || !waitingForTable || app->tableUpdateCheck.busy()) return;
        waitingForTable = false;
        const auto &result = app->lastTableUpdate;
        if (!app->sharedAccess || !result || !samePath(directory, result->directory) || !samePath(file, result->file)) {
            updates = {};
            detail = app->sharedAccess ? L"The table check did not finish." : L"Could not verify Shared Library access.";
        } else {
            updates = result->updates;
            if (!updates.offers.empty()) detail = L"Choose Review updates to see the matching releases.";
            else if (updates.messages.empty()) detail = L"No matching updates found in the sources checked.";
            else detail.clear();
            for (const auto &message : updates.messages) {
                if (!detail.empty()) detail += L"\r\n";
                detail += message;
            }
        }
        refreshReview();
    }
    void layout() override {
        RECT bounds{};
        GetClientRect(window, &bounds);
        const int width = MulDiv(bounds.right, 96, GetDpiForWindow(window));
        const int height = MulDiv(bounds.bottom, 96, GetDpiForWindow(window));
        const int cell = (width - 60) / 2;
        place(Close, width - 106, 10, 82, 34);
        place(GameName, 24, 62, width - 48, 24);
        for (int i = 0; i < int(options.size()); ++i)
            place(button(i), 24 + (i % 2) * (cell + 12), 96 + (i / 2) * 44, cell, 36);
        const int top = 102 + int((options.size() + 1) / 2) * 44;
        place(Status, 24, top, width - 48, std::max(24, height - top - 12));
    }
    void command(int id, int notification) override {
        const auto index = id == Search ? 0 : size_t(id - Search - 10);
        if (notification != BN_CLICKED || index >= options.size()) return;
        const auto action = options[index].action;
        if (action == Action::Check) {
            const auto *table = selectedSimpleTable(app);
            if (!app->sharedAccess || !table || !samePath(directory, table->directory) ||
                !samePath(file, selectedTableFile(app, *table))) {
                status(L"Access or selection changed. Reopen Update game.");
                return;
            }
            waitingForTable = checkSelectedTableUpdates(app, true);
            refreshReview();
        } else {
            chosen = action;
            DestroyWindow(window);
        }
    }
};
} // namespace

void showGameUpdates(AppState *state) {
    const auto *table = selectedSimpleTable(state);
    if (!table) return;
    if (gameUpdateBusy(state)) {
        native::notice::show(state->window, L"Finish the running game, download or installation first.",
                             L"Update game", MB_OK | MB_ICONINFORMATION);
        return;
    }
    const auto directory = table->directory;
    const auto file = selectedTableFile(state, *table);
    const auto root = selectedRomRoot(state, *table);
    const auto profile = selectedTableProfileId(state, *table);
    constexpr bool package = false, registered = false;
    const bool kiki = selectedTableUsesKiki(state) || package || registered;
    auto gameId = profile.substr(0, profile.find(L'/'));
    const auto systemsRoot = std::filesystem::path(findVpxExecutable(state)).parent_path() / L"plugins/kiki/systems";
    bool installedSystem = false;
    if (!root.empty()) {
        const auto &report = inspectRootForListing(state, root);
        installedSystem = report.installedSystem;
        const auto &identity = report.identity;
        if (!identity.gameId.empty()) gameId = native::wide(identity.gameId);
    }
    GameDialog dialog;
    dialog.app = state;
    dialog.directory = directory;
    dialog.file = file;
    dialog.feedUrl = state->workbench.updateFeed;
    dialog.title = L"Update game";
    dialog.heading = selectedDashboardDisplayName(state) + (profile.empty() ? L"" : L"   ·   " + profile);
    dialog.gameRoot = root;
    dialog.systemsRoot = systemsRoot;
    dialog.registered = registered;
    dialog.dataRoot = state->paths.dataRoot;
    dialog.options = native::game_updates::options({kiki, package || registered, !gameId.empty(),
        table->standaloneExtractedRoot, table->integration == TableIntegration::Vpx,
        installedSystem || (registered && !systems::definitions()->root.empty()), state->sharedAccess,
        selectedGameHasDriveFolder(state)});
    for (const auto &offer : state->availableUpdates)
        if (state->sharedAccess &&
            native::update_availability::forGame(offer, directory) && samePath(offer.tableFile, file))
            dialog.updates.offers.push_back(offer);
    dialog.detail = L"Choose what to update. Shared updates affect every game using this VPX installation.";
    dialog.show(state->window, state->workbench.launchpadPalette, 676, 204 + int((dialog.options.size() + 1) / 2) * 44);
    if (dialog.prepared) {
        forgetInspectedRoots(state);
        refreshSimpleSelection(state);
    }
    if (!dialog.chosen) return;
    // The library can refresh while a modal window is open. Never redirect an
    // action to a different card, table or ROM selected during discovery.
    table = selectedSimpleTable(state);
    if (!table || !samePath(table->directory, directory) || !samePath(selectedRomRoot(state, *table), root) ||
        !samePath(selectedTableFile(state, *table), file) || gameUpdateBusy(state)) {
        appendStatus(state, L"The selection or running work changed. Open Update again.");
        return;
    }
    switch (*dialog.chosen) {
    case Action::Review: reviewGameUpdates(state, directory, dialog.updates.offers); break;
    case Action::SystemUpdates: showUpdateChecklist(state); break;
    case Action::Versions: downloadGameVersions(state, directory, gameId); break;
    case Action::Local: beginManualExtractionForSelected(state); break;
    case Action::PinMame: findSelectedPinMameRom(state); break;
    case Action::Drive: showSelectedGameDriveTables(state); break;
    case Action::Vps: searchGameTables(state, table->title); break;
    case Action::LocalTables: refreshSelectedGameTables(state); break;
    case Action::Backglass: showSelectedGameBackglass(state); break;
    case Action::Topper: showSelectedGameTopper(state); break;
    case Action::Artwork: findArtworkForSelectedDashboardItem(state); break;
    case Action::Plugin: updateLatestVpxPackage(state); break;
    case Action::Vpx: updateVisualPinball(state); break;
    case Action::Check: case Action::Components: break;
    }
}
} // namespace kiki::gadget_app
