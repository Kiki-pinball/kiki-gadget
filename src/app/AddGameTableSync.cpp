#include "KikiGadgetOperations.h"
#include "GameUpdates.h"
#include "modules/game_library/workbench/TableFolderSync.h"
#include "modules/game_library/paths/NearbyFolder.h"

namespace kiki::gadget_app {

namespace {
using SyncResult = native::workbench::TableFolderSyncResult;
void scanForSync(AppState *state, std::shared_ptr<const SyncResult> review = {}) {
    const auto directory = state->tableFolderSyncDirectory;
    state->tableFolderSync.request([directory, snapshot = state->workbench, review](const auto &cancel) {
        SyncResult result;
        result.snapshot = snapshot;
        auto scan = native::scanTableFolders(directory, cancel);
        result.count = scan.tables.size();
        result.error = std::move(scan.error);
        if (cancel || !result.error.empty()) return result;
        result.plan = native::workbench::planTableFolderSync(snapshot, scan.tables, directory, &cancel);
        if (review) {
            result.confirmed = true;
            result.changed = !native::workbench::sameSyncInputs(review->snapshot, snapshot) ||
                !review->plan.sameChanges(result.plan) ||
                !native::workbench::sameSyncInputs(review->plan.settings, result.plan.settings);
        }
        return result;
    });
}
} // namespace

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
    scanForSync(state);
}

void finishTableFolderSync(AppState *state) {
    std::unique_ptr<SyncResult> result;
    try { result = state->tableFolderSync.take(); }
    catch (const std::exception &error) {
        state->tableFolderSyncProgress.close();
        native::notice::show(state->window, native::wide(error.what()).c_str(),
            L"Table sync failed", MB_OK | MB_ICONERROR);
        return;
    }
    if (!result) return;
    if (!result->error.empty()) {
        state->tableFolderSyncProgress.close();
        native::notice::show(state->window, result->error.c_str(),
            L"Table sync failed", MB_OK | MB_ICONERROR);
        return;
    }
    const auto directory = state->tableFolderSyncDirectory;
    if (!result->confirmed) {
        const auto &preview = result->plan;
        std::wstring detail = std::to_wstring(preview.reconnected) + L" game folders to reconnect\r\n" +
            std::to_wstring(preview.added) + L" new game folders to add\r\n" +
            std::to_wstring(preview.unchanged) + L" already connected";
        if (!preview.ambiguous.empty()) {
            detail += L"\r\n\r\nFolders with ambiguous names will stay unchanged.";
            for (const auto &folder : preview.ambiguous) detail += L"\r\n" + folder;
        }
        if (!preview.hasChanges()) {
            if (!result->count) detail = L"No table folders were found. Choose the folder containing your game folders, or a folder containing .vpx files. Only that folder and its immediate children are scanned.";
            else detail += L"\r\n\r\nIf a ROM is still missing, choose its folder or ZIP on the game card.";
            state->tableFolderSyncProgress.close();
            native::notice::show(state->window, detail.c_str(), L"No table sync changes",
                MB_OK | MB_ICONINFORMATION);
            return;
        }
        if (!preview.repairs.empty()) {
            detail += L"\r\n\r\nProposed changes to saved paths";
            for (const auto &line : preview.repairs) detail += L"\r\n" + line;
        }
        if (!preview.folderChanges.empty()) detail += L"\r\n\r\nNew default Tables folder\r\n" + directory;
        detail += L"\r\n\r\nApply these changes once? No game files are moved or deleted.";
        if (native::notice::show(state->tableFolderSyncProgress.handle(), detail.c_str(), L"Sync table folders once",
                MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) {
            state->tableFolderSyncProgress.close();
            return;
        }
        if (!state->tableFolderSyncProgress.handle()) return;
        state->tableFolderSyncProgress.setStatus(L"Checking saved paths", directory);
        scanForSync(state, std::shared_ptr<const SyncResult>(std::move(result)));
        return;
    }
    state->tableFolderSyncProgress.close();
    const auto &plan = result->plan;
    auto updated = state->workbench;
    if (state->runtime->running() || state->managedVpxProcess || !result->applyTo(updated)) {
        native::notice::show(state->window,
            L"The game or library changed during review. Run Sync again to review the current paths.",
            L"Table sync paused", MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (!plan.folderChanges.empty()) updated.tablesRoot = directory;
    std::wstring error;
    if (!native::workbench::saveSettings(state->paths, updated, &error)) {
        native::notice::show(state->window, error.c_str(), L"Could not save table sync", MB_OK | MB_ICONERROR);
        return;
    }
    state->workbench = std::move(updated);
    if (!plan.folderChanges.empty() && !rememberSelectedTablesDirectory(state, directory, &error))
        native::notice::show(state->window, error.c_str(), L"Library saved; default folder needs attention", MB_OK | MB_ICONWARNING);
    clearTableUpdates(state);
    forgetInspectedRoots(state);
    refreshSimpleTables(state);
    for (const auto &line : plan.repairs) state->log.write(L"[table-sync] " + line);
    state->log.write(L"[table-sync] reconnected=" + std::to_wstring(plan.reconnected) +
        L" added=" + std::to_wstring(plan.added) + L" ambiguous=" +
        std::to_wstring(plan.ambiguous.size()) + L" root=" + state->tableFolderSyncDirectory);
    native::notice::show(state->window,
        (L"Reconnected " + std::to_wstring(plan.reconnected) + L" game folders, added " +
         std::to_wstring(plan.added) + L" and repaired " + std::to_wstring(plan.repairs.size()) +
         L" saved paths. Your library is refreshing.").c_str(),
        L"Table sync complete", MB_OK | MB_ICONINFORMATION);
}

} // namespace kiki::gadget_app
