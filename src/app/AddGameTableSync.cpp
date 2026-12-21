#include "KikiGadgetOperations.h"
#include "GameUpdates.h"
#include "modules/game_library/workbench/TableFolderSync.h"
#include "modules/game_library/paths/NearbyFolder.h"

namespace kiki::gadget_app {

void beginTableFolderSync(AppState *state) {
    if (!state || state->tableFolderSync.busy()) return;
    if (state->runtime->running() || state->managedVpxProcess) {
        native::notice::show(state->window, L"Finish the running game before reconnecting table folders.",
            L"Game is running", MB_OK | MB_ICONINFORMATION);
        return;
    }
    const auto directory = choosePath(state->window, true,
        L"Choose the new Tables folder (containing your game folders)",
        folderPicker(native::nearby::folder({state->setupSelections.selectedTablesDirectory,
            state->workbench.tablesRoot})));
    if (directory.empty()) return;
    state->tableFolderSyncDirectory = directory;
    if (!state->tableFolderSyncProgress.show(GetModuleHandleW(nullptr), state->window,
            L"Sync table folders once", state->workbench.launchpadPalette, [state] {
                state->tableFolderSync.cancel();
                state->tableFolderSyncProgress.close();
            })) return;
    state->tableFolderSyncProgress.setStatus(L"Finding table folders", directory);
    state->tableFolderSyncProgress.setIndeterminate();
    state->tableFolderSync.request([directory](const auto &cancel) {
        return native::scanTableFolders(directory, cancel);
    });
}

void finishTableFolderSync(AppState *state) {
    std::unique_ptr<native::TableFolderScan> result;
    try { result = state->tableFolderSync.take(); }
    catch (const std::exception &error) {
        state->tableFolderSyncProgress.close();
        native::notice::show(state->window, native::wide(error.what()).c_str(),
            L"Table sync failed", MB_OK | MB_ICONERROR);
        return;
    }
    if (!result) return;
    state->tableFolderSyncProgress.close();
    if (!result->error.empty()) {
        native::notice::show(state->window, result->error.c_str(),
            L"Table sync failed", MB_OK | MB_ICONERROR);
        return;
    }
    auto plan = native::workbench::planTableFolderSync(state->workbench, result->tables,
        state->tableFolderSyncDirectory);
    std::wstring detail = std::to_wstring(plan.reconnected) + L" game folders to reconnect\r\n" +
        std::to_wstring(plan.added) + L" new game folders to add\r\n" +
        std::to_wstring(plan.unchanged) + L" already connected";
    if (!plan.ambiguous.empty()) {
        detail += L"\r\n\r\nThese names match more than one library folder and will be left unchanged:";
        for (const auto &folder : plan.ambiguous) detail += L"\r\n" + folder;
    }
    if (!plan.reconnected && !plan.added) {
        if (result->tables.empty()) detail = L"No table folders were found. Choose the folder containing your game folders, or a folder containing .vpx files. Only that folder and its immediate children are scanned.";
        native::notice::show(state->window, detail.c_str(), L"No table sync changes",
            MB_OK | MB_ICONINFORMATION);
        return;
    }
    detail += L"\r\n\r\nReconnect matching folder names at this location and add new ones?\r\n" +
        state->tableFolderSyncDirectory +
        L"\r\n\r\nSaved game choices, names and favorites are preserved. No files are moved or deleted. This runs once; automatic scanning stays off.";
    if (native::notice::show(state->window, detail.c_str(), L"Sync table folders once",
            MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) return;
    // Timers may complete library preparation while the review dialog is open.
    // Apply the relocation to live preferences, never the earlier snapshot.
    plan = native::workbench::planTableFolderSync(state->workbench, result->tables,
        state->tableFolderSyncDirectory);
    plan.settings.tablesRoot = state->tableFolderSyncDirectory;
    // Sync only reconnects paths; it never reads or sets up a table. A saved
    // table that is no longer at its reconnected path follows the same-named
    // file in the game's folder, or the folder's only table.
    std::vector<native::workbench::DiscoveredGamePaths> games;
    games.reserve(result->tables.size());
    for (const auto &table : result->tables)
        games.push_back({gameSelectionIdentity(table), table.tableFiles, table.extractedRomRoots});
    const auto repairs = native::workbench::repairGameSelectionPaths(&plan.settings, games);
    std::wstring error;
    if (!native::workbench::saveSettings(state->paths, plan.settings, &error)) {
        native::notice::show(state->window, error.c_str(), L"Could not save table sync", MB_OK | MB_ICONERROR);
        return;
    }
    state->workbench = std::move(plan.settings);
    if (!rememberSelectedTablesDirectory(state, state->tableFolderSyncDirectory, &error))
        native::notice::show(state->window, error.c_str(), L"Library saved; default folder needs attention", MB_OK | MB_ICONWARNING);
    clearTableUpdates(state);
    forgetInspectedRoots(state);
    refreshSimpleTables(state);
    for (const auto &line : repairs) state->log.write(line);
    state->log.write(L"[table-sync] reconnected=" + std::to_wstring(plan.reconnected) +
        L" added=" + std::to_wstring(plan.added) + L" ambiguous=" +
        std::to_wstring(plan.ambiguous.size()) + L" root=" + state->tableFolderSyncDirectory);
    native::notice::show(state->window,
        (L"Reconnected " + std::to_wstring(plan.reconnected) + L" game folders and added " +
         std::to_wstring(plan.added) + L". Your library is refreshing.").c_str(),
        L"Table sync complete", MB_OK | MB_ICONINFORMATION);
}

} // namespace kiki::gadget_app
