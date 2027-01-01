#include "KikiGadgetOperations.h"
#include "SystemTableSelection.h"
#include "LibraryArtwork.h"
#include "modules/launchpad/artwork/CustomArtwork.h"
#include "../modules/game_library/paths/NearbyFolder.h"

namespace kiki::gadget_app {

namespace {
void refreshDashboardPresentation(AppState *state) {
    const int selectedIndex = selectedSimpleTableIndex(state);
    // Only presentation order changed. Keep discovered files, inferred artwork,
    // readiness, and the selected game's workspace; none need a disk rescan.
    std::vector<kiki::launchpad::dashboard::DiscoveredItem> discovered;
    for (const auto &table : state->tables)
        discovered.push_back({table.directory, table.title});
    auto ordered = kiki::launchpad::dashboard::presentFavoritesFirstAndAlphabetically(
        discovered, state->workbench.dashboardPreferences);
    auto tables = std::move(state->tables);
    auto readiness = std::move(state->gameReadiness);
    state->tables.clear();
    state->gameReadiness.clear();
    state->tables.reserve(tables.size());
    state->gameReadiness.reserve(tables.size());
    size_t selection = 0;
    for (size_t index = 0; index < ordered.size(); ++index) {
        auto &item = ordered[index];
        const size_t previous = item.discoveredIndex;
        item.artworkPath = libraryArtworkPath(tables[previous],
            gameSelection(state, tables[previous], false), item.artworkPath, state->inferredRootArtwork);
        if (previous == static_cast<size_t>(selectedIndex)) selection = index;
        state->tables.push_back(std::move(tables[previous]));
        state->gameReadiness.push_back(previous < readiness.size()
            ? readiness[previous] : kiki::native::game_readiness::State{});
        item.discoveredIndex = index;
    }
    state->dashboardItems = std::move(ordered);
    HWND list = GetDlgItem(state->window, IdSimpleTableList);
    SendMessageW(list, WM_SETREDRAW, FALSE, 0);
    SendMessageW(list, LB_RESETCONTENT, 0, 0);
    for (size_t index = 0; index < state->tables.size(); ++index) {
        const std::wstring label = dashboardDisplayName(state, index);
        SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
    }
    SendMessageW(list, LB_SETCURSEL, selection, 0);
    rebuildGalleryConfigurationTooltips(list);
    SendMessageW(list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(list, nullptr, FALSE);
    refreshSimpleSelection(state);
}
} // namespace

void beginManualExtractionForSelected(AppState *state, const std::wstring &launchTable) {
    const auto *selected = selectedSimpleTable(state);
    if (!selected || !selectedTableUsesKiki(state)) return;
    const auto entry = *selected;
    const auto *table = &entry;
    const auto *selection = gameSelection(state, *table, false);
    const bool manualTable = selection && selection->manualTableSelection;
    if (selectedTableFile(state, *table).empty() && !manualTable &&
        table->tableFiles.size() == 1) {
        if (!prepareInstalledTableChoice(state, *table, table->tableFiles.front())) return;
        gameSelection(state, *table, true)->tableFile = table->tableFiles.front();
        state->tableIntegrationsCurrent = false;
        kiki::native::workbench::saveSettings(
            state->paths, state->workbench, nullptr);
    } else if (selectedTableFile(state, *table).empty() &&
               (manualTable || table->tableFiles.size() > 1)) {
        kiki::native::notice::show(state->window,
                    L"Choose which VPX table belongs to this game before installing its game files.",
                    L"Choose the table first", MB_OK | MB_ICONINFORMATION);
        if (!chooseTableFileForSelected(state)) return;
    }
    const std::wstring source = choosePath(
        state->window, false,
        L"Select a Kiki or VPMU SPIKE 2 ZIP, Stern SD card image or legacy package",
        gameImagePicker(kiki::native::nearby::folder(
            {importDownloadsFolder(state), table->directory})));
    if (source.empty()) return;
    bool romSet = false;
    const std::wstring landing = importLandingLeaf(source, nullptr, &romSet);
    if (!prepareTableStorage(state, table->directory)) return;
    const std::wstring destination = kiki::native::joinPath(
        kiki::native::library_onboarding::plannedStorageDirectory(
            table->directory, L"images", {}), landing);
    if (!romSet && kiki::native::directoryExists(destination)) {
        const auto existing = kiki::native::inspect::inspectForImport(destination);
        if (existing.kind == "native_system" && kiki::native::rom_launch::extractedRootCanRun(existing)) {
            offerImportedRomVersion(state, table->directory, existing, launchTable);
            return;
        }
        kiki::native::notice::show(
            state->window,
            (kiki::native::inspect::importProblem(existing) +
             L"\r\n\r\nThe existing folder was left unchanged:\r\n" + destination).c_str(),
            L"This package needs an empty destination", MB_OK | MB_ICONWARNING);
        return;
    }
    std::error_code directoryError;
    fs::create_directories(kiki::native::directoryOf(destination),
                           directoryError);
    if (directoryError) {
        kiki::native::notice::show(
            state->window,
            (L"Kiki could not create the table workspace folders:\r\n\r\n" +
             kiki::native::directoryOf(destination) + L"\r\n\r\n" +
             kiki::native::wide(directoryError.message())).c_str(),
            L"Installation folder is unavailable", MB_OK | MB_ICONERROR);
        return;
    }
    state->pendingImportTableDirectory = table->directory;
    state->pendingImportSource = source;
    state->pendingImportDestination = destination;
    state->pendingImportKey.clear();
    state->pendingImportDashboardName.clear();
    state->pendingImportCreatesStandaloneLibraryItem = false;
    applyImport(state, false, launchTable);
}

void removeSelectedGameFromLibrary(AppState *state) {
    const auto *selected = selectedSimpleTable(state);
    if (!selected) return;
    const std::wstring directory = selected->directory;
    const auto identity = gameSelectionIdentity(*selected);
    const std::wstring prompt =
        L"Remove this game from Kiki's library?\r\n\r\n" + directory +
        L"\r\n\r\nKiki forgets its saved choices for this game (table file, ROM folder, and per-game options), so adding it back starts fresh. No table, ROM, state, or configuration files will be deleted.";
    if (kiki::native::notice::show(state->window, prompt.c_str(), L"Remove game from library",
                    MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
        return;
    if (state->runtime->running()) stopRuntime(state);
    auto &choices = state->workbench.gameSelections;
    if (auto *choice = native::workbench::findGameSelection(state->workbench, identity))
        choices.erase(choices.begin() + (choice - choices.data()));
    kiki::native::workbench::removeTableDirectory(
        &state->workbench, directory);
    kiki::launchpad::dashboard::removePreference(
        &state->workbench.dashboardPreferences, directory);
    kiki::native::workbench::saveSettings(state->paths, state->workbench,
                                           nullptr);
    state->log.write(L"[launchpad] removed registered game " + directory +
                     L" and its saved selection without deleting files");
    refreshSimpleTables(state);
}

void renameSelectedDashboardItem(AppState *state) {
    const auto *selected = selectedSimpleTable(state);
    if (!selected) return;
    const std::wstring directory = selected->directory;
    std::wstring name = selectedDashboardDisplayName(state);
    kiki::native::text_entry::Options options;
    options.emptyValueMessage = L"Enter a name for this dashboard item.";
    if (!kiki::native::text_entry::show(
            state->window, L"Rename dashboard item",
            L"This changes only the dashboard label. Game folders and ROM identity stay unchanged.",
            name, &name, dialogTheme(state), options))
        return;
    kiki::launchpad::dashboard::setDisplayName(
        &state->workbench.dashboardPreferences, directory, name);
    kiki::native::workbench::saveSettings(
        state->paths, state->workbench, nullptr);
    refreshDashboardPresentation(state);
}

void toggleSelectedDashboardFavorite(AppState *state) {
    const int selectedIndex = selectedSimpleTableIndex(state);
    const auto *selected = selectedSimpleTable(state);
    if (!selected || selectedIndex < 0) return;
    const auto *presentation = dashboardPresentation(
        state, static_cast<size_t>(selectedIndex));
    const std::wstring directory = selected->directory;
    kiki::launchpad::dashboard::setFavorite(
        &state->workbench.dashboardPreferences, directory,
        !(presentation && presentation->favorite));
    std::wstring error;
    if (!kiki::native::workbench::saveSettings(
            state->paths, state->workbench, &error)) {
        kiki::launchpad::dashboard::setFavorite(
            &state->workbench.dashboardPreferences, directory,
            presentation && presentation->favorite);
        kiki::native::notice::show(state->window, error.c_str(),
            L"Favorite was not saved", MB_OK | MB_ICONWARNING);
        return;
    }
    refreshDashboardPresentation(state);
}

void chooseArtworkForSelectedDashboardItem(AppState *state) {
    const auto *selected = selectedSimpleTable(state);
    if (!selected) return;
    const std::wstring directory = selected->directory;
    const std::wstring artwork = chooseDashboardArtwork(
        state->window, kiki::native::nearby::folder({directory}));
    if (artwork.empty()) return;
    applyArtworkForSelectedDashboardItem(state, artwork);
}

void applyArtworkForSelectedDashboardItem(AppState *state, const std::wstring &artwork) {
    const auto *selected = selectedSimpleTable(state);
    if (!selected || artwork.empty()) return;
    const std::wstring directory = selected->directory;
    if (!state->dashboardArtwork.canLoad(artwork)) {
        kiki::native::notice::show(state->window,
                    L"Kiki could not read that image. Choose a PNG, JPEG, WebP, BMP, GIF, or TIFF file. Images must be at most 16 megapixels. WebP requires the Windows WebP image codec.",
                    L"Dashboard image was not changed",
                    MB_OK | MB_ICONWARNING);
        return;
    }
    fs::path stored;
    std::wstring error;
    bool created = false;
    if (!kiki::native::artwork::copyCustomImage(
            artwork, state->paths.configDirectory, &stored, &error, &created)) {
        kiki::native::notice::show(state->window, error.c_str(), L"Artwork was not saved", MB_OK | MB_ICONERROR);
        return;
    }
    const auto previous = state->workbench.dashboardPreferences;
    kiki::launchpad::dashboard::setArtworkPath(
        &state->workbench.dashboardPreferences, directory, stored.wstring());
    if (!kiki::native::workbench::saveSettings(state->paths, state->workbench, &error)) {
        state->workbench.dashboardPreferences = previous;
        if (created) {
            std::error_code cleanupError;
            fs::remove(stored, cleanupError);
        }
        kiki::native::notice::show(state->window, error.c_str(), L"Card image was not saved", MB_OK | MB_ICONERROR);
        return;
    }
    refreshDashboardPresentation(state);
}

void removeArtworkFromSelectedDashboardItem(AppState *state) {
    const int selectedIndex = selectedSimpleTableIndex(state);
    const auto *selected = selectedSimpleTable(state);
    const auto *presentation = selectedIndex < 0 ? nullptr :
        dashboardPresentation(state, static_cast<size_t>(selectedIndex));
    if (!selected || !presentation || presentation->artworkPath.empty()) return;
    const std::wstring directory = selected->directory;
    const std::wstring artwork = presentation->artworkPath;
    kiki::launchpad::dashboard::setArtworkPath(
        &state->workbench.dashboardPreferences, directory, L"");
    state->dashboardArtwork.forget(artwork);
    kiki::native::workbench::saveSettings(
        state->paths, state->workbench, nullptr);
    refreshDashboardPresentation(state);
}

}  // namespace kiki::gadget_app
