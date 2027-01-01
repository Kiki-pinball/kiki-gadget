#include "KikiGadgetOperations.h"
#include <algorithm>
#include "modules/game_library/inspection/ImportedProfile.h"
#include "../modules/game_library/paths/NearbyFolder.h"
#include "modules/runtime/host/RuntimeHost.h"
#include "modules/vpx/table_script/TableScript.h"

namespace kiki::gadget_app {
namespace {
namespace scripts = kiki::native::table_script;
constexpr int kUseRom = 1, kKeep = 2;

bool selectionBusy(AppState *state) {
    return state->runtime->running() || state->managedVpxProcess || state->remoteSession.running();
}
void showSelectionError(AppState *state, const std::wstring &text) {
    kiki::native::notice::show(state->window, text.c_str(), L"ROM selection", MB_OK | MB_ICONINFORMATION);
}

bool saveRomSelection(AppState *state, const native::TableEntry &table,
                      const std::wstring &path, const wchar_t *failure) {
    const auto before = state->workbench;
    gameSelection(state, table, true)->romRoot = path;
    std::wstring error;
    if (!native::workbench::saveSettings(state->paths, state->workbench, &error)) {
        state->workbench = before;
        std::wstring restoreError;
        if (!native::workbench::saveSettings(state->paths, state->workbench, &restoreError))
            error += L"\r\nThe previous settings could not be restored on disk. " + restoreError;
        showSelectionError(state, std::wstring(failure) + L"\r\n\r\n" + error);
        return false;
    }
    state->tableIntegrationsCurrent = false;
    state->libraryProfiles.forgetVersions();
    return true;
}
}

bool chooseRomRootForTable(AppState *state, const kiki::native::TableEntry &table) {
    const auto directory = table.directory;
    const auto selected = selectedRomRoot(state, table);
    const auto roots = native::library_onboarding::installedRomChoices(native::installedRomRoots(directory), selected);
    std::wstring path;
    if (!roots.empty()) {
        std::vector<native::choice::Item> items;
        int initial = 1;
        for (const auto &root : roots) {
            const auto id = static_cast<int>(items.size()) + 1;
            const bool current = !selected.empty() && samePath(root, selected);
            if (current) initial = id;
            items.push_back({id, fs::path(root).filename().wstring(),
                             current ? L"Current selection" : fs::path(root).parent_path().wstring()});
        }
        const auto browse = static_cast<int>(items.size()) + 1;
        items.push_back({browse, L"Browse for a folder...", L"Use a game you already extracted."});
        const int picked = native::choice::show(state->window, L"Choose ROM",
            L"Which installation should this game use?", L"Your files stay where they are.",
            items, initial, dialogTheme(state));
        if (picked <= 0 || picked > browse) return false;
        if (picked != browse) path = roots[static_cast<size_t>(picked - 1)];
    }
    if (path.empty())
        path = choosePath(state->window, true, L"Choose an existing extracted ROM folder",
            folderPicker(native::nearby::folder({native::library_onboarding::tableImagesDirectory(directory),
                                                 directory})));
    if (path.empty()) return false;
    // Both pickers run a modal loop. A library refresh can replace table references.
    const auto *active = selectedSimpleTable(state);
    if (!active || !samePath(active->directory, directory)) return false;
    const auto report = native::inspect::inspectRoot(path);
    if (!native::rom_launch::extractedRootCanRun(report)) {
        showSelectionError(state, native::inspect::importProblem(report));
        return false;
    }
    if (explainAndRejectMismatchedRom(state, *active, report)) return false;
    if (!saveRomSelection(state, *active, report.path, L"The ROM selection could not be saved."))
        return false;
    state->inspectedRoots[lowercase(fs::path(report.path).lexically_normal().wstring())] = report;
    refreshSelectedTableReadiness(state);
    synchronizeSelectedGameState(state, GameStateUse::Prepare);
    return true;
}

void offerImportedRomVersion(AppState *state, const std::wstring &requestedDirectory,
                             const kiki::native::inspect::RootReport &root,
                             const std::wstring &launchTable) {
    const auto tableDirectory = requestedDirectory;
    const auto *table = selectedSimpleTable(state);
    if (!table || !samePath(table->directory, tableDirectory) ||
        !kiki::native::rom_launch::extractedRootCanRun(root)) {
        showSelectionError(state, L"The imported files need review before they can be selected:\r\n\r\n" + root.path);
        return;
    }
    // A refresh may already have discovered the new ROM. Only infer a previous
    // choice from exactly two roots, one of which is the new installation.
    const auto *saved = gameSelection(state, *table, false);
    const auto &roots = table->extractedRomRoots;
    if ((!saved || saved->romRoot.empty()) && table->integration == TableIntegration::Kiki &&
        roots.size() == 2) {
        const bool first = samePath(roots.front(), root.path);
        const bool last = samePath(roots.back(), root.path);
        if (first != last) {
            const auto &prior = first ? roots.back() : roots.front();
            if (!saveRomSelection(state, *table, prior,
                    L"The ROM is installed, but the previous selection could not be saved.")) return;
            refreshSimpleSelection(state);
            table = selectedSimpleTable(state);
            if (!table || !samePath(table->directory, tableDirectory)) return;
        }
    }
    if (explainAndRejectMismatchedRom(state, *table, root)) return;
    if (state->tableScriptRunning || selectionBusy(state)) {
        showSelectionError(state, L"The ROM is installed. Finish the current table inspection or running game before changing ROM versions.");
        return;
    }
    LaunchSettings launch;
    if (!settingsFromRoot(root, *table, state->paths, &launch,
                          state->probe.path)) return;
    std::wstring tableFile = selectedTableFile(state, *table);
    if (tableFile.empty() && table->tableFiles.size() == 1) tableFile = table->tableFiles.front();
    if (launch.spike2RomSet) {
        // VPX receives the selected ZIP. No script rewrite or runtime catalog
        // probe is needed to offer an installed version to the player.
        TableScriptResult result;
        result.launchTable = launchTable;
        result.tableDirectory = tableDirectory;
        result.table = tableFile;
        result.profile = launch.profileId;
        result.romRoot = root.path;
        result.romSupported = result.spike2RomSet = true;
        finishImportedRomSelection(state, result);
        return;
    }
    const auto paths = state->paths;
    const auto runtime = state->probe.path;
    const auto profile = launch.profileId;
    const auto destination = root.path;
    const auto window = state->window;
    if (state->tableScriptWorker.joinable()) state->tableScriptWorker.join();
    state->tableScriptRunning = true;
    try {
        state->tableScriptWorker = std::thread([paths, runtime, profile, destination, tableDirectory, tableFile, window, root, launchTable]() {
            auto result = std::make_unique<TableScriptResult>();
            result->launchTable = launchTable;
            result->tableDirectory = tableDirectory; result->table = tableFile;
            result->profile = profile; result->romRoot = destination;
            try {
                result->romSupported = kiki::native::inspect::importedProfileSupported(root, profile, [&] {
                    std::vector<std::wstring> profiles;
                    return kiki::native::probeRuntimeMachineProfileIds(runtime, &profiles, &result->error) &&
                        std::any_of(profiles.begin(), profiles.end(), [&](const auto &id) { return _wcsicmp(id.c_str(), profile.c_str()) == 0; });
                });
                if (!result->romSupported && root.kind == "native_system")
                    result->error = L"The installed game package could not verify " + profile + L".";
                if (result->romSupported && !tableFile.empty()) {
                    std::string script;
                    result->scriptPath = scripts::localOverride(tableFile).wstring();
                    if (scripts::read(paths.applicationDirectory, paths.dataRoot, tableFile, &script, &result->error))
                        result->scriptProfile = kiki::native::wide(scripts::profileFromScript(script));
                }
            } catch (const std::exception &) { result->error = L"The table script could not be checked. Review its ROM version in VPX."; }
            if (PostMessageW(window, kTableScriptFinishedMessage, 0, reinterpret_cast<LPARAM>(result.get()))) result.release();
        });
    } catch (const std::exception &) {
        state->tableScriptRunning = false;
        showSelectionError(state, L"The ROM is installed, but its selection check could not start. Try selecting the ROM again.");
    }
    appendStatus(state, L"ROM installed. Checking the version and selected table before offering the switch...");
}

void finishImportedRomSelection(AppState *state, const TableScriptResult &result) {
    const auto *table = selectedSimpleTable(state);
    if (!table || !samePath(table->directory, result.tableDirectory)) return;
    const auto selectedFile = selectedTableFile(state, *table);
    if (!selectedFile.empty() && !samePath(selectedFile, result.table)) return;
    if (!result.romSupported) {
        const auto reason = result.error.empty()
            ? L"The installed runtime does not provide " + result.profile + L"." : result.error;
        showSelectionError(state, L"The ROM files are installed. The current selection is unchanged.\r\n\r\n" + reason);
        return;
    }
    if (selectionBusy(state)) {
        showSelectionError(state, L"The ROM is installed. Close the running game before switching versions.");
        return;
    }
    const auto identity = gameSelectionIdentity(*table);
    const auto current = selectedRomRoot(state, *table);
    const bool otherVersion = (!current.empty() && !samePath(current, result.romRoot)) ||
        std::any_of(table->extractedRomRoots.begin(), table->extractedRomRoots.end(),
            [&](const auto &path) { return !samePath(path, result.romRoot); });
    if (!native::inspect::canSelectImport(otherVersion, result.spike2RomSet, !result.table.empty(),
                                          result.profile, result.scriptProfile, result.error)) {
        const auto content = kiki::native::library_onboarding::romSelectionSummary({
            result.profile, result.romRoot, current, result.table,
            result.scriptProfile, result.scriptPath, result.spike2RomSet});
        const int action = kiki::native::choice::show(state->window, L"ROM version installed",
            L"Use this ROM version now?", content,
            {{kUseRom, L"Use this ROM", L"Select " + result.profile},
             {kKeep, current.empty() ? L"Choose later" : L"Keep current version", L"Leave this ROM installed for later"}}, kUseRom, dialogTheme(state));
        if (action != kUseRom || selectionBusy(state)) return;
    }
    // The choice dialog can dispatch a library refresh. Never use the old row.
    table = selectedSimpleTable(state);
    if (!table || !samePath(table->directory, result.tableDirectory) ||
        gameSelectionIdentity(*table).name != identity.name ||
        !samePath(selectedTableFile(state, *table), selectedFile) ||
        !samePath(selectedRomRoot(state, *table), current)) return;
    if (!saveRomSelection(state, *table, result.romRoot,
            L"The ROM is installed, but its selection could not be saved.")) return;
    appendStatus(state, L"Selected " + result.profile + L". Table scripts were left unchanged.");
    refreshSimpleSelection(state);
    synchronizeSelectedGameState(state, GameStateUse::Prepare);
    if (result.error.empty())
        resumeTableLaunch(state, result.launchTable, result.romRoot);
}
}
