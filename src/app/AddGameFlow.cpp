#include "KikiGadgetOperations.h"
#include "GameUpdates.h"
#include "SystemTableSelection.h"
#include "AddGameSourceChoices.h"
#include "VpmuCommands.h"
#include "../modules/game_library/paths/NearbyFolder.h"

namespace kiki::gadget_app {
namespace {

namespace nearby = kiki::native::nearby;

std::wstring chooseImportTableFolder(HWND owner,
                                      const std::wstring &currentTableFolder) {
    return choosePath(owner, true,
                      L"Select the table folder that will contain kiki (or create a new folder)",
                      folderPicker(nearby::folder({currentTableFolder})));
}

// Reuse an existing native package only after validating its installation.
void connectExistingNativePackage(AppState *state,
                                   const std::wstring &tableDirectory,
                                   const std::wstring &destination) {
    const auto existing = kiki::native::inspect::inspectForImport(destination);
    if (existing.kind != "native_system" || !kiki::native::rom_launch::extractedRootCanRun(existing)) {
        kiki::native::notice::show(
            state->window,
            (kiki::native::inspect::importProblem(existing) +
             L"\r\n\r\nThe existing folder was left unchanged:\r\n" + destination).c_str(),
            L"Import needs an empty destination", MB_OK | MB_ICONWARNING);
        return;
    }
    registerTableDirectory(state, tableDirectory);
    refreshSimpleTables(state, [state, tableDirectory, existing] {
        if (!selectTableDirectory(state, tableDirectory)) return;
        offerImportedRomVersion(state, tableDirectory, existing);
    });
    selectTableDirectory(state, tableDirectory);
}

}  // namespace

int chooseAddGameSource(HWND owner) {
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.style = CS_HREDRAW | CS_VREDRAW;
    windowClass.lpfnWndProc = addGameSourceProcedure;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.hbrBackground = nullptr;
    windowClass.lpszClassName = kAddGameSourceClass;
    if (!RegisterClassExW(&windowClass) &&
        GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return IDCANCEL;

    const UINT dpi = owner ? GetDpiForWindow(owner) : 96;
    const int width = dpiPixels(dpi, add_game_sources::width);
    const int height = dpiPixels(dpi, 522);
    const POINT origin =
        kiki::native::custom_window_chrome::centeredOverOwner(owner, width,
                                                              height);
    AddGameSourceContext context;
    context.state = owner ? reinterpret_cast<AppState *>(
        GetWindowLongPtrW(owner, GWLP_USERDATA)) : nullptr;
    HWND dialog = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_CONTROLPARENT, kAddGameSourceClass,
        L"Add a game", WS_POPUP, origin.x, origin.y, width, height, owner,
        nullptr, instance, &context);
    if (!dialog) return IDCANCEL;
    kiki::native::owned_dialog::roundCorners(dialog, width, height,
                                             dpiPixels(dpi, 28), nullptr);
    kiki::native::owned_dialog::runLoop(owner, dialog, GetDlgItem(dialog, add_game_sources::primary));
    return context.result;
}

void beginArchiveImport(AppState *state, const std::wstring &source,
                        const ArchiveImportHints &hints) {
    if (hints.displayName.empty() && hints.landingLeaf.empty() &&
        !_wcsicmp(fs::path(source).extension().c_str(), L".zip"))
        return importTableOrGame(state, source);
    importGameVersion(state, source, hints, {});
}

void importGameVersion(AppState *state, const std::wstring &source, const ArchiveImportHints &hints,
                       const std::wstring &directory) {
    if (!state || source.empty()) return;
    if (state->extractionRunning) return;
    if (!chooseStorageDefaults(state, true)) return;
    std::wstring detectedName;
    bool romSet = false, spike2 = false;
    std::wstring landing = importLandingLeaf(source, &detectedName, &romSet, &spike2);
    if (!romSet && !hints.landingLeaf.empty()) landing = hints.landingLeaf;
    if (!hints.displayName.empty()) detectedName = hints.displayName;
    std::wstring suggestedParent = state->setupSelections.selectedTablesDirectory;
    if (suggestedParent.empty()) {
        const auto vpx = findVpxExecutable(state);
        suggestedParent = vpx.empty() ? L"C:\\Tables"
            : (fs::path(vpx).parent_path() / L"Tables").wstring();
    }
    kiki::native::stern::DestinationOffer offer{
        suggestedParent, landing,
        &chooseImportTableFolder, storageParent(state, L"images"), romSet, spike2, source};
    auto install = [state, source, landing, romSet, imagesParent = offer.imagesParent](
                       const std::wstring &tableName, const std::wstring &selectedTableDirectory) {
        if (state->extractionRunning) {
            appendStatus(state, L"Finish the current installation before adding another game.");
            return;
        }
        kiki::native::library_onboarding::TableImportPlan plan;
        std::wstring planError;
        if (!kiki::native::library_onboarding::planTableImport(
                selectedTableDirectory, landing, &plan, &planError, imagesParent)) {
            kiki::native::notice::show(state->window, planError.c_str(),
                L"Check the table folder", MB_OK | MB_ICONWARNING);
            return;
        }
        const std::wstring &tableDirectory = plan.tableDirectory;
        state->pendingImportTableDirectory.clear();
        if (!prepareTableStorage(state, tableDirectory)) return;
        // The table drive may have required a table-local fallback during setup.
        const auto destination = native::joinPath(
            native::library_onboarding::plannedStorageDirectory(tableDirectory, L"images", {}),
            native::library_onboarding::safeImportLeafName(landing));
        if (!romSet && kiki::native::directoryExists(destination)) {
            connectExistingNativePackage(state, tableDirectory, destination);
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
                L"Import storage is unavailable", MB_OK | MB_ICONERROR);
            return;
        }
        state->pendingImportSource = source;
        state->pendingImportDestination = destination;
        state->pendingImportKey.clear();
        state->pendingImportDashboardName = plan.reusesTable ? std::wstring() : tableName;
        state->pendingImportTableDirectory = tableDirectory;
        state->pendingImportCreatesStandaloneLibraryItem = false;
        applyImport(state, /*skipConfirmation=*/true);
    };
    if (!directory.empty()) return install({}, directory);
    native::stern::showTableSetupWindow(state->window, detectedName,
        native::stern::SetupSource::Archive, std::move(install), &offer);
}

void beginAddGame(AppState *state) {
    const int sourceKind = chooseAddGameSource(state->window);
    if (sourceKind == IDCANCEL) return;
    if (sourceKind == kAddTableSync) {
        beginTableFolderSync(state);
        return;
    }
    if (sourceKind == kAddSearchVps) {
        beginVpsSearch(state);
        return;
    }
    if (sourceKind == kAddGameDownload) {
        beginGameDownload(state);
        return;
    }
    if (sourceKind == kAddExistingTable) {
        const std::wstring directory = choosePath(
            state->window, true, L"Choose an existing table folder",
            folderPicker(nearby::folder(
                {state->setupSelections.selectedTablesDirectory,
                 state->workbench.tablesRoot})));
        if (directory.empty()) return;
        const auto inspected = kiki::native::discoverRegisteredTables(
            {directory}, &state->log);
        if (inspected.empty()) return;
        const auto &table = inspected.front();
        if (table.tableFiles.empty() && table.profileId.empty() &&
            !kiki::native::directoryExists(
                kiki::native::library_onboarding::tableKikiDirectory(
                    table.directory))) {
            const int answer = kiki::native::notice::show(
                state->window,
                L"This folder does not currently contain a .vpx table or Kiki metadata. Add it anyway to install game files or configure it later?",
                L"Add incomplete game folder",
                MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2);
            if (answer != IDYES) return;
        }
        const bool added = registerTableDirectory(state, directory);
        std::wstring installed;
        if (added && table.extractedRomRoots.size() == 1) {
            auto *choice = gameSelection(state, table, true);
            if (choice->romRoot.empty()) choice->romRoot = table.extractedRomRoots.front();
            kiki::native::workbench::saveSettings(state->paths, state->workbench, nullptr);
        }
        if (added && table.tableFiles.size() == 1) {
            if (!prepareInstalledTableChoice(state, table, table.tableFiles.front())) return;
            gameSelection(state, table, true)->tableFile = table.tableFiles.front();
            if (kiki::native::workbench::saveSettings(state->paths, state->workbench, nullptr))
                installed = table.tableFiles.front();
        }
        refreshSimpleTables(state, [state, directory, added, installed] {
            if (!installed.empty()) queueInstalledTableLayout(state, installed);
            if (!selectTableDirectory(state, directory)) return;
            if (!added)
                kiki::native::notice::show(state->window,
                    L"That folder is already in this Kiki library.",
                    L"Game already added", MB_OK | MB_ICONINFORMATION);
            const auto *selected = selectedSimpleTable(state);
            if (added && selected && selected->extractedRomRoots.size() > 1 &&
                chooseRomRootForTable(state, *selected))
                refreshSimpleSelection(state);
        });
        selectTableDirectory(state, directory);
        return;
    }
    if (sourceKind == kAddExtraction) {
        const std::wstring source = choosePath(
            state->window, true, L"Choose the extracted game folder",
            folderPicker(nearby::folder(
                {state->setupSelections.selectedTablesDirectory,
                 state->workbench.libraryRoot})));
        if (source.empty()) return;
        const auto root = kiki::native::inspect::inspectForImport(source);
        if (root.layoutStatus != "complete" ||
            root.identity.gameId.empty() ||
            root.identity.version.empty() ||
            root.runtime.gameBinary.empty()) {
            kiki::native::notice::show(
                state->window,
                kiki::native::inspect::importProblem(root).c_str(),
                L"Existing extraction was not added",
                MB_OK | MB_ICONWARNING);
            return;
        }
        const bool added = registerTableDirectory(state, root.path);
        refreshSimpleTables(state, [state, root] {
            if (!selectTableDirectory(state, root.path)) return;
            if (const auto *table = selectedSimpleTable(state)) {
                gameSelection(state, *table, true)->romRoot = root.path;
                kiki::native::workbench::saveSettings(state->paths, state->workbench, nullptr);
                refreshSimpleSelection(state);
            }
        });
        selectTableDirectory(state, root.path);
        state->log.write(L"[launchpad] registered standalone extracted root " +
                         root.path);
        kiki::native::notice::show(
            state->window,
            added
                ? L"The extracted game was added without moving or copying it. ROM Test and the authoring tools can use it now.\r\n\r\nIt is not configured for VPX yet. The red corner on its card marks that state; right-click the card and choose Configure for VPX when you are ready."
                : L"That extracted root is already in this Kiki library.",
            added ? L"Standalone ROM added" : L"Game already added",
            MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (sourceKind == kAddArchive) {
        const std::wstring source = choosePath(
            state->window, false,
            L"Choose a ROM set, SD card image or game package",
            gameImagePicker(importDownloadsFolder(state)));
        if (source.empty()) return;
        // The destination review confirms the installation before writing.
        beginArchiveImport(state, source);
        return;
    }
}

// Onboarding is only for an installation that has never selected VPX.
// Existing installations use targeted recovery instead of restarting setup.
void addGameGuided(AppState *state) {
    if (!state) return;
    if (!state->setupSelections.vpxWasSelected()) {
        state->resumeAddGameAfterSetup = true;
        runGuidedSetup(state);
        return;
    }
    if (findVpxExecutable(state).empty()) {
        handleMaintenanceCommand(state, kTroubleChangeVpx);
        return;
    }
    if (!state->probe.ready) {
        offerRuntimeInstallationRecovery(state, state->probe.detail);
        return;
    }
    beginAddGame(state);
}

void cancelPendingAddGame(AppState *state) {
    if (state) state->resumeAddGameAfterSetup = false;
}

void continuePendingAddGame(AppState *state) {
    if (!state || !state->resumeAddGameAfterSetup) return;
    state->resumeAddGameAfterSetup = false;
    beginAddGame(state);
}

}  // namespace kiki::gadget_app
