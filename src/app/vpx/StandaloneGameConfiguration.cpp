#include "../KikiGadgetOperations.h"
#include "../SystemTableSelection.h"
#include "../TableFileAcceptance.h"
#include "../../modules/game_library/paths/NearbyFolder.h"

namespace kiki::gadget_app {
namespace {

bool connectStandaloneRootToExistingTable(
    AppState *state, const kiki::native::inspect::RootReport &root,
    const std::wstring &registeredRoot) {
    namespace nearby = kiki::native::nearby;
    const std::wstring tableFile = choosePath(
        state->window, false, L"Choose the VPX table for this game",
        vpxTablePicker(nearby::folder(
            {registeredRoot, nearby::tableRootAboveRomRoot(root.path),
             state->setupSelections.selectedTablesDirectory})));
    if (tableFile.empty()) return false;
    const std::wstring tableDirectory =
        fs::path(tableFile).parent_path().wstring();
    if (!kiki::native::regularFile(tableFile) ||
        !vpxTableFileInsideGameFolder(tableFile, tableDirectory)) {
        kiki::native::notice::show(state->window,
                    L"Choose an existing .vpx table file.",
                    L"That is not a VPX table", MB_OK | MB_ICONWARNING);
        return false;
    }

    auto discovered = kiki::native::discoverRegisteredTables(
        {tableDirectory}, &state->log);
    if (discovered.size() != 1) {
        kiki::native::notice::show(state->window,
                    L"Kiki could not inspect that table's folder.",
                    L"VPX table was not connected", MB_OK | MB_ICONWARNING);
        return false;
    }
    if (!discovered.front().profileId.empty() &&
        explainAndRejectMismatchedRom(state, discovered.front(), root))
        return false;

    if (!prepareInstalledTableChoice(state, discovered.front(), tableFile) || !prepareTableStorage(state, tableDirectory)) return false;
    kiki::native::workbench::removeTableDirectory(
        &state->workbench, registeredRoot);
    kiki::native::workbench::addTableDirectory(
        &state->workbench, tableDirectory);
    kiki::native::workbench::saveSettings(
        state->paths, state->workbench, nullptr);
    auto *selection = gameSelection(state, discovered.front(), true);
    selection->tableFile = tableFile;
    selection->manualTableSelection = true;
    selection->ignoredNewerTable.clear();
    selection->romRoot = root.path;
    std::wstring error;
    if (!kiki::native::workbench::saveSettings(state->paths, state->workbench, &error)) {
        appendStatus(state, L"Could not save the table link: " + error);
        return false;
    }
    refreshSimpleTables(state, [state, tableFile] {
        queueInstalledTableLayout(state, tableFile);
    });
    selectTableDirectory(state, tableDirectory);
    appendStatus(state, L"Connected the extracted ROM to " + fs::path(tableFile).filename().wstring());
    return true;
}

}  // namespace

void configureSelectedStandaloneRootForVpx(AppState *state, bool chooseExistingOnly) {
    const auto *selected = selectedSimpleTable(state);
    if (!selected || !selected->standaloneExtractedRoot) return;
    const std::wstring registeredRoot = selected->directory;
    const auto root = kiki::native::inspect::inspectRoot(
        selectedRomRoot(state, *selected));
    if (root.layoutStatus != "complete" ||
        root.identity.gameId.empty() || root.identity.version.empty() ||
        root.runtime.gameBinary.empty()) {
        kiki::native::notice::show(
            state->window,
            L"The registered extracted root is no longer complete. The library entry was left unchanged.",
            L"VPX setup cannot continue", MB_OK | MB_ICONWARNING);
        return;
    }
    const int setupChoice = chooseExistingOnly ? 1 : kiki::native::choice::show(
        state->window, L"Set up VPX",
        L"How do you want to connect this ROM to Visual Pinball?",
        L"Choose your existing game table, or create a new blank authoring workspace.",
        {{1, L"Choose existing VPX table",
          L"Select the .vpx file you already use for this game"},
         {2, L"Create blank table workspace",
          L"Make a new Completely Blank Table and Kiki folder structure"}},
        1, dialogTheme(state));
    if (setupChoice == kiki::native::choice::kDismissed) return;
    if (setupChoice == 1) {
        connectStandaloneRootToExistingTable(state, root, registeredRoot);
        return;
    }
    if (!ensureTablesDirectorySelected(state)) return;

    std::wstring blankTableSource;
    if (!chooseCompletelyBlankTableSource(state, &blankTableSource)) return;
    const auto createWorkspace = [state, root, registeredRoot, blankTableSource,
                                  parent = state->setupSelections.selectedTablesDirectory](
                                     std::wstring tableName, std::wstring) {
        const auto plan = kiki::native::workbench::planWorkspace(
            root, parent, tableName,
            blankTableSource);
        if (!plan.ready) {
            std::wstring blockers;
            for (const auto &blocker : plan.blockers)
                blockers += L"\u2022 " + blocker + L"\r\n";
            if (plan.alreadyExists)
                blockers +=
                    L"\r\nThat folder may already be a table workspace. Add it through Add game > Add existing table folder, then choose this extracted ROM from its maintenance menu. Kiki will not merge into a non-empty folder automatically.";
            kiki::native::notice::show(state->window, blockers.c_str(),
                        L"VPX workspace was not changed",
                        MB_OK | MB_ICONWARNING);
            return;
        }

        if (!chooseStorageDefaults(state, true)) return;
        const std::wstring preview =
            L"Kiki will configure this extracted game for VPX at:\r\n\r\n" +
            plan.tableDirectory +
            L"\r\n\r\nIt will create a same-named .vpx file using the same template as File > New > Completely Blank Table in VPinballX_BGFX64.exe, plus kiki\\images, kiki\\states, a table sidecar, and author notes. The images entry is a directory link to the exact extracted root, so the source is not moved, copied, or modified. Writable runtime state is kept separate.\r\n\r\nContinue?";
        if (kiki::native::notice::show(state->window, preview.c_str(),
                        L"Configure for VPX",
                        MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON1) != IDYES)
            return;
        std::wstring error;
        if (!kiki::native::workbench::createWorkspace(
                state->paths, plan, &error)) {
            kiki::native::notice::show(state->window, error.c_str(),
                        L"VPX workspace was not created",
                        MB_OK | MB_ICONERROR);
            return;
        }

        // The new workspace contains only a link to the user's extracted ROM and an empty save scaffold.
        // Register it even if a requested external drive is unavailable, so storage setup can be retried.
        prepareTableStorage(state, plan.tableDirectory, true);
        kiki::native::workbench::removeTableDirectory(
            &state->workbench, registeredRoot);
        kiki::native::workbench::addTableDirectory(
            &state->workbench, plan.tableDirectory);
        kiki::native::workbench::saveSettings(
            state->paths, state->workbench, nullptr);
        state->log.write(L"[launchpad] configured standalone root for VPX at " +
                         plan.tableDirectory + L" using " + root.path);
        refreshSimpleTables(state, [state, plan, root] {
            if (!selectTableDirectory(state, plan.tableDirectory)) return;
            if (const auto *configured = selectedSimpleTable(state)) {
                auto *selection = gameSelection(state, *configured, true);
                selection->tableFile = plan.tableFile;
                selection->romRoot = root.path;
                kiki::native::workbench::saveSettings(state->paths, state->workbench, nullptr);
                state->tableIntegrationsCurrent = false;
                refreshSimpleSelection(state);
                synchronizeSelectedGameState(state, GameStateUse::Prepare);
            }
        });
        selectTableDirectory(state, plan.tableDirectory);
        if (kiki::native::notice::show(
                state->window,
                L"The VPX layout and same-named Completely Blank Table are ready. The extracted root is still usable by Run ROM, and the new workspace contains the plugin image link and writable states directory.\r\n\r\nOpen the table workspace now?",
                L"Configured for VPX",
                MB_YESNO | MB_ICONINFORMATION) == IDYES)
            ShellExecuteW(state->window, L"open", plan.tableDirectory.c_str(),
                          nullptr, nullptr, SW_SHOWNORMAL);
    };
    native::stern::showTableSetupWindow(state->window, native::wide(root.identity.gameId),
        native::stern::SetupSource::ExtractedRom, createWorkspace);
}

}  // namespace kiki::gadget_app
