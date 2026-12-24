#include "TableActions.h"
#include "KikiGadgetOperations.h"

namespace kiki::gadget_app {

std::wstring rootDisplayName(const kiki::native::inspect::RootReport &root) {
    std::wstring game = kiki::native::wide(root.identity.gameId);
    const std::wstring catalogName =
        kiki::native::stern::displayNameForExactReleaseMatch(game);
    if (!catalogName.empty()) return catalogName;
    std::replace(game.begin(), game.end(), L'_', L' ');
    bool capitalize = true;
    for (wchar_t &character : game) {
        if (capitalize) character = std::towupper(character);
        capitalize = character == L' ' || character == L'-';
    }
    const std::wstring version = kiki::native::wide(root.identity.version);
    return game + (version.empty() ? L"" : L"  " + version);
}

int selectedSimpleTableIndex(const AppState *state) {
    if (!state || !state->window) return -1;
    const LRESULT selected = SendMessageW(
        GetDlgItem(state->window, IdSimpleTableList), LB_GETCURSEL, 0, 0);
    if (selected == LB_ERR ||
        static_cast<size_t>(selected) >= state->tables.size())
        return -1;
    return static_cast<int>(selected);
}

const kiki::native::TableEntry *selectedSimpleTable(AppState *state) {
    const int selected = selectedSimpleTableIndex(state);
    return selected < 0 ? nullptr : &state->tables[static_cast<size_t>(selected)];
}

const kiki::launchpad::dashboard::PresentedItem *dashboardPresentation(
    const AppState *state, size_t index) {
    return state && index < state->dashboardItems.size()
        ? &state->dashboardItems[index] : nullptr;
}

std::wstring dashboardDisplayName(const AppState *state, size_t index) {
    if (const auto *presentation = dashboardPresentation(state, index))
        return presentation->displayName;
    return state && index < state->tables.size()
        ? state->tables[index].title : std::wstring();
}

std::wstring selectedDashboardDisplayName(const AppState *state) {
    const int index = selectedSimpleTableIndex(state);
    return index < 0 ? std::wstring()
                     : dashboardDisplayName(state, static_cast<size_t>(index));
}

// Paint and layout only read the applied snapshot. A null result means pending.
const kiki::table_actions::Availability *selectedTableAvailability(
        const AppState *state, const kiki::native::TableEntry *table) {
    static const kiki::table_actions::Availability unlinked;
    if (!table || !kiki::table_actions::label()) return &unlinked;
    if (!state->tableAvailabilityApplied ||
        _wcsicmp(table->directory.c_str(), state->tableAvailabilityDirectory.c_str()) != 0) return nullptr;
    return &state->tableAvailability;
}

static const kiki::table_actions::Availability *linkedGame(const AppState *state, LRESULT selected) {
    if (selected < 0 || static_cast<size_t>(selected) >= state->tables.size()) return nullptr;
    return selectedTableAvailability(state, &state->tables[static_cast<size_t>(selected)]);
}

void refreshSelectedTableAvailability(AppState *state, bool force) {
    // The public edition has no linked tables; never schedule work for it.
    if (!state || !kiki::table_actions::label()) return;
    const auto *table = selectedSimpleTable(state);
    const std::wstring directory = table ? table->directory : std::wstring();
    const std::wstring file = table ? selectedTableFile(state, *table) : std::wstring();
    const std::wstring key = file.empty() ? std::wstring() : state->paths.dataRoot + L"|" + directory + L"|" + file;
    // Selection refreshes are frequent. Keep an applied or pending check of the same table.
    if (!force && key == state->tableAvailabilityRequest && directory == state->tableAvailabilityDirectory &&
        (state->tableAvailabilityApplied || state->tableAvailabilityCheck.busy()))
        return;
    if (force) state->tableIntegrationsCurrent = false;
    state->tableAvailabilityRequest = key;
    state->tableAvailabilityDirectory = directory;
    state->tableAvailability = {};
    // Without a table file there is nothing linked to inspect.
    state->tableAvailabilityApplied = key.empty();
    if (key.empty()) {
        state->tableAvailabilityCheck.cancel();
        return;
    }
    state->tableAvailabilityCheck.request([data = fs::path(state->paths.dataRoot), path = fs::path(file)](const auto &cancel) {
        return kiki::table_actions::availability(data, path, cancel);
    });
    usePollTimerIntervalAppropriateForVisibleWork(state);
}

void finishSelectedTableAvailability(AppState *state) {
    if (!state->tableAvailabilityCheck.busy()) return;
    GUITHREADINFO gui{};
    gui.cbSize = sizeof(gui);
    // Like game preparation, apply only once no modal loop or menu is open.
    if (!IsWindowEnabled(state->window) ||
        (GetGUIThreadInfo(0, &gui) && (gui.flags & GUI_INMENUMODE))) return;
    std::unique_ptr<kiki::table_actions::Availability> result;
    try { result = state->tableAvailabilityCheck.take(); }
    catch (const std::exception &error) {
        // Stay pending, which reads as not ready, until the selection is checked again.
        state->log.write(L"[table-actions] availability check failed: " + kiki::native::wide(error.what()));
        return;
    }
    // A superseded request yields nothing; only the latest result applies.
    if (!result) return;
    state->tableAvailability = std::move(*result);
    state->tableAvailabilityApplied = true;
    refreshSimpleSelection(state);
    InvalidateRect(GetDlgItem(state->window, IdSimpleTableList), nullptr, FALSE);
    usePollTimerIntervalAppropriateForVisibleWork(state);
}

bool selectedGameReady(const AppState *state) {
    if (!state || !state->window) return false;
    const LRESULT selected = SendMessageW(
        GetDlgItem(state->window, IdSimpleTableList), LB_GETCURSEL, 0, 0);
    const auto game = linkedGame(state, selected);
    if (!game) return false;
    if (game->linked) return game->ready;
    return selected != LB_ERR && selected >= 0 &&
           static_cast<size_t>(selected) < state->gameReadiness.size() &&
           state->gameReadiness[static_cast<size_t>(selected)].ready();
}

bool selectedRomReady(const AppState *state) {
    if (!state || !state->window) return false;
    const LRESULT selected = SendMessageW(
        GetDlgItem(state->window, IdSimpleTableList), LB_GETCURSEL, 0, 0);
    const auto game = linkedGame(state, selected);
    if (!game) return false;
    if (game->linked) return game->ready;
    return selected != LB_ERR && selected >= 0 &&
           static_cast<size_t>(selected) < state->gameReadiness.size() &&
           state->gameReadiness[static_cast<size_t>(selected)].rom;
}

bool selectedVpxReady(const AppState *state) {
    if (!state || !state->window) return false;
    const LRESULT selected = SendMessageW(
        GetDlgItem(state->window, IdSimpleTableList), LB_GETCURSEL, 0, 0);
    const auto game = linkedGame(state, selected);
    if (!game) return false;
    if (game->linked) return game->ready;
    return selected != LB_ERR && selected >= 0 &&
           static_cast<size_t>(selected) < state->gameReadiness.size() &&
           state->gameReadiness[static_cast<size_t>(selected)].vpx;
}

std::wstring lowercase(std::wstring value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](wchar_t character) { return std::towlower(character); });
    return value;
}

std::wstring gameSelectionIdentity(const kiki::native::TableEntry &table) {
    return lowercase(table.profileId.empty() ? table.title : table.profileId);
}

kiki::native::workbench::GameSelection *gameSelection(
    AppState *state, const kiki::native::TableEntry &table, bool create) {
    const std::wstring identity = gameSelectionIdentity(table);
    const auto found = std::find_if(
        state->workbench.gameSelections.begin(),
        state->workbench.gameSelections.end(), [&](const auto &selection) {
            return _wcsicmp(selection.identity.c_str(), identity.c_str()) == 0;
        });
    if (found != state->workbench.gameSelections.end()) return &*found;
    if (!create) return nullptr;
    auto &selection = state->workbench.gameSelections.emplace_back();
    selection.identity = identity;
    return &selection;
}

static kiki::native::rom_association::Compatibility romCompatibility(
    const kiki::native::TableEntry &table, const kiki::native::inspect::RootReport &root,
    const kiki::native::MachineProfiles &profiles) {
    using namespace kiki::native;
    const auto direct = rom_association::compareTableProfileWithExtractedRom(
        table.profileId, root.identity.gameId, root.identity.version);
    if (direct != rom_association::Compatibility::DifferentGame || root.identity.titleDirectory.empty())
        return direct;
    const auto id = rom_launch::resolveCanonicalRuntimeProfileId(
        wide(root.identity.gameId) + L"/" + wide(root.identity.version),
        wide(root.identity.titleDirectory), profiles);
    return rom_association::compareTableProfileWithExtractedRom(
        table.profileId, utf8(id.substr(0, id.find(L'/'))), root.identity.version);
}

bool extractedRomMatchesTableProfile(
    const kiki::native::TableEntry &table, const kiki::native::inspect::RootReport &root,
    const PortablePaths &paths, const kiki::native::MachineProfiles &profiles) {
    using namespace kiki::native;
    if (!rom_association::canAssociateWithoutWarning(romCompatibility(table, root, profiles)))
        return false;
    // A missing/offline catalog is inconclusive. Independent systems verify
    // their own packages. Neither decision controls the table's VPX route.
    if (profiles.empty() || root.kind == "native_system") return rom_launch::extractedRootCanRun(root);
    LaunchSettings launch;
    if (!settingsFromRoot(root, table, paths, &launch, profiles)) return false;
    return std::any_of(profiles.begin(), profiles.end(), [&](const auto &entry) {
        return _wcsicmp(entry.profileId.c_str(), launch.profileId.c_str()) == 0;
    });
}

bool explainAndRejectMismatchedRom(
    AppState *state, const kiki::native::TableEntry &table,
    const kiki::native::inspect::RootReport &root) {
    using kiki::native::rom_association::Compatibility;
    const Compatibility compatibility = romCompatibility(
        table, root, *kiki::native::runtimeMachineProfiles(state->probe.path));
    if (kiki::native::rom_association::canAssociateWithoutWarning(
            compatibility))
        return false;

    const std::wstring found = kiki::native::wide(root.identity.gameId) +
        L"/" + kiki::native::wide(root.identity.version);
    std::wstring reason = compatibility == Compatibility::DifferentGame
        ? L"The selected table and ROM identify different games."
        : compatibility == Compatibility::DifferentVersion
            ? L"The selected table and ROM identify different software releases."
            : L"This table's Kiki profile is malformed and cannot be compared safely.";
    const std::wstring profileSource =
        kiki::native::regularFile(table.tableIni)
            ? L"\r\nProfile read from:\r\n" + table.tableIni
            : std::wstring();
    kiki::native::notice::show(
        state->window,
        (reason + L"\r\n\r\nTable profile:\r\n" + table.profileId +
         profileSource + L"\r\n\r\nSelected ROM:\r\n" + found +
         L"\r\n\r\nChoose the ROM release that matches this table. Your current selection is unchanged.").c_str(),
        L"This ROM does not match the selected table",
        MB_OK | MB_ICONWARNING);
    return true;
}

}  // namespace kiki::gadget_app
