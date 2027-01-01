#include "KikiGadgetOperations.h"
#include "TableStorageSidecars.h"
#include "modules/vpx/companion_files/MachineTableDefaults.h"

namespace kiki::gadget_app {

bool offerTableSidecar(AppState *state, const std::wstring &tableFile,
                       const std::wstring &romRoot) {
    if (!state || tableFile.empty()) return false;
    if (!kiki::native::managed_vpx::existingTableSidecar(tableFile).empty()) return true;
    std::string gameId, version;
    const auto *table = selectedSimpleTable(state);
    const auto rootPath = !romRoot.empty() ? romRoot
        : table ? selectedRomRoot(state, *table) : std::wstring();
    if (rootPath.empty()) return false;
    const auto &root = inspectRootForListing(state, rootPath);
    if (!kiki::native::rom_launch::extractedRootCanRun(root) ||
        root.identity.gameId.empty() || root.identity.version.empty()) return false;
    gameId = root.identity.gameId;
    version = root.identity.version;
    const auto companionChoice = chooseTableCompanionMode(state, tableFile,
        {kiki::native::companion_files::namedPath(tableFile,
            kiki::native::companion_files::Kind::Ini, kiki::native::companion_files::Mode::Shared).wstring()});
    const auto mode = companionChoice.mode;
    if (mode == kiki::native::companion_files::Mode::Leave) {
        appendStatus(state, L"Launch cancelled. This table needs an INI. Check Table files, then choose Set up & launch in VPX.");
        return false;
    }
    const bool shared = mode == kiki::native::companion_files::Mode::Shared;
    std::string initialSettings; std::wstring preparationError;
    if(!kiki::native::machine_defaults::starter(state->paths.dataRoot,vpxSettingsIniPath(state),state->workbench.machineType,
            state->workbench.automaticTableDefaults,&initialSettings,&preparationError,kiki::native::companion_files::layoutFormat(state->workbench.vpxExecutable))) {
        kiki::native::notice::show(state->window,preparationError.c_str(),L"Table preferences need attention",MB_OK | MB_ICONERROR);
        return false;
    }
    applyStorageToStarter(fs::path(tableFile).parent_path(), &initialSettings);
    // Set up & launch creates the missing INI. Existing files are never replaced.
    std::wstring created, error;
    const bool saved = kiki::native::maintenance::createProfileSidecar(
        tableFile, gameId, version, &created, &error, shared, initialSettings);
    if (!saved) {
        state->log.write(L"[table-ini] " + error);
        kiki::native::notice::show(state->window, error.c_str(),
                                  L"Table INI was not created", MB_OK | MB_ICONERROR);
        return false;
    }
    rememberTableCompanionChoice(state, tableFile, companionChoice);
    state->log.write(L"[table-ini] created " + created);
    appendStatus(state, L"Created " + fs::path(created).filename().wstring());
    return true;
}

}  // namespace kiki::gadget_app
