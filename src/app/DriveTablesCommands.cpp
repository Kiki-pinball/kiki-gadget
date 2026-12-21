#include "KikiGadgetOperations.h"
#include "modules/runtime/host/LinkedPlatforms.h"
#include "TableFileAcceptance.h"
#include "modules/launchpad/dashboard/VpxNextStep.h"
#include "SystemTableSelection.h"
#include "modules/game_library/stern/SternGameCode.h"

#include "../modules/launchpad/drive_tables/DriveTablesWindow.h"

#include <filesystem>

namespace kiki::gadget_app {
namespace {

std::wstring fileName(const std::wstring &path) {
    return std::filesystem::path(path).filename().wstring();
}
} // namespace

/* Records a table the Drive window put in the game folder, the same way
 * chooseTableFileForSelected records a hand-picked file: the selection,
 * the settings file, the readiness lights, the backglass that may need to
 * follow, then the card. The window may outlive a change of selection, so
 * the path is checked against the game that is selected now. */
bool recordInstalledTable(AppState *state, const std::wstring &path) {
    const auto *table = selectedSimpleTable(state);
    if (!table || !vpxTableFileInsideGameFolder(path, table->directory)) {
        appendStatus(state, L"Downloaded " + fileName(path) +
                                L"; select its game to use it.");
        return false;
    }
    if (state->runtime->running()) {
        appendStatus(state, L"Downloaded " + fileName(path) +
                                L"; stop the ROM, then choose it as the table.");
        return false;
    }
    if (!selectGameTableFile(state, *table, path, true)) return false;
    refreshSimpleSelection(state);
    highlightVpxNextStep(state);
    appendStatus(state, L"Table installed. Use the VPX button on the game card to continue.");
    return true;
}

native::drive_tables::GameKey selectedDriveGame(AppState *state) {
    const auto identity = selectedGameIdentity(state, true);
    return {identity.known() ? identity.title : selectedDashboardDisplayName(state),
            identity.edition, identity.year, identity.gameId};
}

bool selectedGameHasDriveFolder(AppState *state) {
    if (!state || !state->sharedAccess) return false;
    const auto *table = selectedSimpleTable(state);
    if (!table) return false;
    const auto game = selectedDriveGame(state);
    // Card visibility must never trigger a ROM inspection on a cache miss.
    bool spike = false;
    if (table->integration == TableIntegration::Kiki) {
        const auto root = fs::path(selectedRomRoot(state, *table)).lexically_normal().wstring();
        const auto cached = state->inspectedRoots.find(lowercase(root));
        if (cached != state->inspectedRoots.end()) {
            const auto &platform = cached->second.runtime.platform;
            spike = native::linked::supports(platform);
        }
        if (!spike && !game.gameId.empty()) {
            for (const auto *image : native::stern::sdImagesForGame(game.gameId))
                if (native::stern::supportsSdImage(image->platform, image->secure)) spike = true;
        }
    }
    return native::drive_tables::showTableFolder(state->driveFolders, game, spike);
}

void showSelectedGameDriveTables(AppState *state) {
    if (!selectedGameHasDriveFolder(state)) return;
    const auto *table = selectedSimpleTable(state);
    if (!table) return;
    if (table->directory.empty()) {
        kiki::native::notice::show(
            state->window,
            L"This game has no folder for a table to land in. Register the "
            L"game's folder first.",
            L"No game folder", MB_OK | MB_ICONINFORMATION);
        return;
    }
    kiki::native::drive_tables::DriveTablesContext context;
    context.gameDisplayName = selectedDashboardDisplayName(state);
    const auto identity = selectedDriveGame(state);
    context.initialFolders = state->driveFolders;
    context.title = identity.title;
    context.edition = identity.edition;
    context.year = identity.year;
    context.gameId = identity.gameId;
    const std::wstring originalDirectory = table->directory;
    const bool standalone = table->standaloneExtractedRoot;
    const std::wstring romRoot = standalone ? selectedRomRoot(state, *table) : std::wstring();
    context.tableDirectory = originalDirectory;
    context.currentTableFile = standalone ? std::wstring() : selectedTableFile(state, *table);
    if (standalone) {
        const auto destination = choosePath(state->window, true,
            L"Choose a separate game folder for the downloaded VPX table",
            PathPicker{state->setupSelections.selectedTablesDirectory});
        if (destination.empty()) return;
        if (!kiki::native::vpx_next_step::separateTableFolder(destination, romRoot)) {
            kiki::native::notice::show(state->window,
                L"Choose a table folder outside the extracted ROM. The ROM will stay where it is.",
                L"Choose a separate table folder", MB_OK | MB_ICONINFORMATION);
            return;
        }
        context.tableDirectory = destination;
    }
    context.launchpadPalette = state->workbench.launchpadPalette;
    context.paths = &state->paths;
    context.log = &state->log;
    context.reportStatus = [state](const std::wstring &text) {
        appendStatus(state, text);
    };
    const std::wstring destination = context.tableDirectory;
    context.onTableInstalled = [state, standalone, originalDirectory, romRoot, destination](const std::wstring &path) {
        completeDriveTableUpdates(state,destination,path);
        if (!standalone) return recordInstalledTable(state, path);
        if (!vpxTableFileInsideGameFolder(path, destination) || state->runtime->running()) return false;
        const auto &registered = state->workbench.tableDirectories;
        if (std::none_of(registered.begin(), registered.end(), [&](const auto &folder) {
                return samePath(folder, originalDirectory) || samePath(folder, destination);
            })) return false;
        auto discovered = kiki::native::discoverRegisteredTables({destination}, &state->log);
        if (discovered.size() != 1) {
            appendStatus(state, L"The table downloaded, but its folder could not be registered. Add its folder through Add game.");
            return false;
        }
        const auto root = kiki::native::inspect::inspectRoot(romRoot);
        if (!discovered.front().profileId.empty() &&
            explainAndRejectMismatchedRom(state, discovered.front(), root)) return false;
        if (!prepareInstalledTableChoice(state, discovered.front(), path)) return false;
        const auto previousSettings = state->workbench;
        auto *selection = gameSelection(state, discovered.front(), true);
        selection->tableFile = path;
        selection->manualTableSelection = true;
        selection->ignoredNewerTable.clear();
        selection->romRoot = romRoot;
        namespace dashboard = kiki::launchpad::dashboard;
        if (!dashboard::findPreference(state->workbench.dashboardPreferences, destination)) {
            if (const auto *preference = dashboard::findPreference(
                    state->workbench.dashboardPreferences, originalDirectory)) {
                auto moved = *preference;
                moved.directory = destination;
                state->workbench.dashboardPreferences.push_back(std::move(moved));
            }
        }
        kiki::native::workbench::addTableDirectory(&state->workbench, destination);
        kiki::native::workbench::removeTableDirectory(&state->workbench, originalDirectory);
        std::wstring error;
        if (!kiki::native::workbench::saveSettings(state->paths, state->workbench, &error)) {
            state->workbench = previousSettings;
            appendStatus(state, L"The table downloaded, but its ROM association was not saved: " + error);
            return false;
        }
        const auto *current = selectedSimpleTable(state);
        const bool follow = current && samePath(current->directory, originalDirectory);
        refreshSimpleTables(state, [state, destination, path] {
            const auto *selected = selectedSimpleTable(state);
            if (!selected || !samePath(selected->directory, destination)) {
                appendStatus(state, L"Downloaded " + fileName(path) + L"; select its game to use it.");
                return;
            }
            // A failed selection reports its own reason; never claim success.
            if (!selectGameTableFile(state, *selected, path, true)) return;
            // The standalone ROM conversion already persisted its first table above.
            queueInstalledTableLayout(state, selectedTableFile(state, *selected));
            highlightVpxNextStep(state);
            appendStatus(state, L"Table installed. Use the VPX button on its game card to continue.");
        });
        if (follow) selectTableDirectory(state, destination);
        return true;
    };
    context.onContinue = [state, destination](const std::wstring &) {
        state->vpxActionPulsePending = destination;
        if (selectTableDirectory(state, destination)) highlightVpxNextStep(state);
        else appendStatus(state, L"The library is updating. The installed game's next step will appear shortly.");
    };
    kiki::native::drive_tables::showDriveTablesWindow(
        state->window, GetModuleHandleW(nullptr), context);
}

}  // namespace kiki::gadget_app
