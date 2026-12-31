#include "TableActions.h"
#include <algorithm>
#include "KikiGadgetOperations.h"
#include "modules/runtime/packages/SystemTableSetup.h"
#include "TableIntegration.h"
#include "modules/vpx/table_script/TableScript.h"
#include "modules/game_library/stern/SternGameCode.h"

namespace kiki::gadget_app {
namespace {
constexpr auto detectorRevision = L"3";

std::wstring fingerprint(const std::wstring &table) {
    auto source = kiki::native::table_script::localOverride(table);
    if (source.empty()) source = table;
    std::error_code error;
    const auto time = fs::last_write_time(source, error);
    if (error) return source.wstring() + L"|unavailable";
    const auto size = fs::file_size(source, error);
    return source.wstring() + L"|" + std::to_wstring(time.time_since_epoch().count()) +
        L"|" + (error ? L"unavailable" : std::to_wstring(size));
}

/* The canonical wording for an automatic inspection result, shared by the
 * scan itself and every later session that reuses the saved result. */
const wchar_t *inspectionDetail(TableIntegration integration) {
    switch (integration) {
        case TableIntegration::Kiki:
            return L"The active table script loads Kiki.";
        case TableIntegration::Vpmu:
            return L"The active table script uses the VPMU plugin in Visual Pinball.";
        case TableIntegration::Vpx:
            return L"The active table script does not load Kiki. VPX manages this table's controllers and ROMs.";
        case TableIntegration::Unknown:
            break;
    }
    return L"The script uses a loader Gadget cannot identify. Choose Table type from the table's menu.";
}

std::wstring integrationName(TableIntegration integration) {
    return integration == TableIntegration::Kiki ? L"kiki"
         : integration == TableIntegration::Vpmu ? L"vpmu"
         : integration == TableIntegration::Vpx  ? L"vpx"
                                                 : L"unknown";
}

TableIntegration namedIntegration(const std::wstring &name) {
    return name == L"kiki" ? TableIntegration::Kiki
         : name == L"vpmu" ? TableIntegration::Vpmu
         : name == L"vpx"  ? TableIntegration::Vpx
                           : TableIntegration::Unknown;
}

std::wstring romRequirementName(kiki::native::table_script::RomRequirement requirement) {
    using kiki::native::table_script::RomRequirement;
    return requirement == RomRequirement::None     ? L"none"
         : requirement == RomRequirement::Required ? L"required"
                                                   : L"unknown";
}

kiki::native::table_script::RomRequirement namedRomRequirement(
    const std::wstring &name) {
    using kiki::native::table_script::RomRequirement;
    return name == L"none"     ? RomRequirement::None
         : name == L"required" ? RomRequirement::Required
                               : RomRequirement::Unknown;
}

/* Candidate set names persist as one comma-joined value; valid ROM names
 * never contain a comma. */
std::wstring joinedCandidates(const std::vector<std::string> &candidates) {
    std::wstring joined;
    for (const auto &candidate : candidates) {
        if (!joined.empty()) joined += L',';
        joined += kiki::native::wide(candidate);
    }
    return joined;
}

std::vector<std::string> splitCandidates(const std::wstring &joined) {
    std::vector<std::string> candidates;
    for (size_t begin = 0; begin <= joined.size();) {
        auto end = joined.find(L',', begin);
        if (end == std::wstring::npos) end = joined.size();
        if (end > begin) candidates.push_back(kiki::native::utf8(joined.substr(begin, end - begin)));
        begin = end + 1;
    }
    return candidates;
}

/* A tile created from Kiki game files - an SD-card extraction, an added
 * extracted ROM root, or a downloaded game - is a Kiki table by
 * construction. Its script is never read to decide the type. */
bool builtFromKikiGameFiles(const kiki::native::TableEntry &table,
                            const kiki::native::workbench::GameSelection *selection) {
    return (selection && !selection->romRoot.empty()) ||
           !table.extractedRomRoots.empty() || table.standaloneExtractedRoot ||
           !table.profileId.empty();
}

void applyDetection(kiki::native::TableEntry *table, const std::wstring &path,
                    TableIntegration integration,
                    const kiki::native::table_script::PinMameRom &rom,
                    const std::wstring &detail) {
    table->integration = integration;
    table->integrationTable = path;
    table->integrationDetail = detail;
    table->pinMameRom = rom;
}
}

bool selectedTableUsesKiki(AppState *state) {
    const auto *table = selectedSimpleTable(state);
    if (const auto linked = selectedTableAvailability(state, table); linked && linked->linked) return true;
    return table && table->integration == TableIntegration::Kiki;
}

void queueInstalledTableLayout(AppState *state, const std::wstring &path) {
    auto &pending = state->installedTablesAwaitingLayout;
    if (path.empty() || std::any_of(pending.begin(), pending.end(),
            [&](const auto &file) { return samePath(file, path); })) return;
    pending.push_back(path);
    // Force one completion even when the table type was already cached.
    state->tableIntegrationsCurrent = false;
    beginTableIntegrationScan(state);
}

bool libraryHasVpxTables(const AppState *state) {
    if (!state) return false;
    std::vector<TableIntegration> integrations;
    for (const auto &table : state->tables)
        integrations.push_back(table.integration);
    return kiki::native::table_script::showIntegrationBadges(integrations);
}

// Restoring cards is entirely in-memory. Only a new or explicitly edited
// table may request a script read; unrelated unknown cards stay untouched.
static TableIntegrationResults applyKnownIntegrations(AppState *state) {
    TableIntegrationResults checks;
    for (auto &table : state->tables) {
        const bool spike1 = kiki::native::stern::isSpike1Profile(table.profileId);
        auto path = selectedTableFile(state, table);
        if (path.empty() && table.tableFiles.size() == 1) path = table.tableFiles.front();
        if (path.empty()) {
            // A standalone ROM is still usable while a choice of VPX files
            // is unresolved. This neither selects nor approves any table.
            const auto *saved = gameSelection(state, table, false);
            const bool hasRoot = (saved && !saved->romRoot.empty()) || table.extractedRomRoots.size() == 1;
            const bool otherController = saved && native::workbench::knownIntegrationOverride(saved->integrationOverride) &&
                saved->integrationOverride != L"kiki";
            const bool standalone = hasRoot && !otherController;
            table.integration = spike1 ? TableIntegration::Vpx :
                (table.tableFiles.empty() || standalone) ? TableIntegration::Kiki : TableIntegration::Unknown;
            table.integrationTable.clear();
            table.pinMameRom = {};
            table.integrationDetail = L"Choose the VPX table to identify its integration.";
            continue;
        }
        const auto *selection = gameSelection(state, table, false);
        const auto override = kiki::native::workbench::integrationOverrideForTable(selection, path);
        const auto found = state->tableIntegrationCache.find(lowercase(path));
        const bool cached = found != state->tableIntegrationCache.end();
        const bool requested = std::any_of(state->integrationRequests.begin(), state->integrationRequests.end(),
            [&](const auto &directory) { return samePath(directory, table.directory); }) ||
            std::any_of(state->installedTablesAwaitingLayout.begin(), state->installedTablesAwaitingLayout.end(),
            [&](const auto &installed) { return samePath(installed, path); });
        const bool detected = selection &&
            native::table_script::knownDetection(selection->detectedIntegration) &&
            (!requested || selection->detectedIntegrationRevision == detectorRevision) &&
            samePath(selection->detectedFile, path);
        const kiki::native::table_script::PinMameRom detectedRom =
            detected ? kiki::native::table_script::PinMameRom{
                           namedRomRequirement(selection->detectedRomRequirement),
                           kiki::native::utf8(selection->detectedRomName),
                           splitCandidates(selection->detectedRomCandidates)}
                     : kiki::native::table_script::PinMameRom{};
        if (override == L"vpmu") {
            applyDetection(&table, path, TableIntegration::Vpmu,
                detected ? detectedRom : cached ? found->second.pinMameRom : native::table_script::PinMameRom{},
                L"VPMU was chosen manually. Visual Pinball loads the VPMU plugin.");
            if (requested && !detected && !cached) checks.push_back({table.directory, path});
        } else if (spike1) {
            const bool detectedVpx = detected && selection->detectedIntegration == L"vpx";
            applyDetection(&table, path, TableIntegration::Vpx,
                detectedVpx ? detectedRom : kiki::native::table_script::PinMameRom{},
                L"Spike 1 runs through Visual Pinball and PinMAME, not the Kiki runtime.");
            if (selection && !selection->pinMameRomName.empty())
                table.pinMameRom = {kiki::native::table_script::RomRequirement::Required,
                    kiki::native::utf8(selection->pinMameRomName), {}};
            else if (cached) table.pinMameRom = found->second.pinMameRom;
            else if (requested && !detectedVpx) checks.push_back({table.directory, path});
        } else if (override == L"scripted") {
            applyDetection(&table, path, TableIntegration::Vpx,
                {kiki::native::table_script::RomRequirement::None, {}},
                L"Scripting was chosen manually. No external ROM is required.");
        } else if (override == L"kiki") {
            applyDetection(&table, path, TableIntegration::Kiki, {},
                           L"Table type was chosen manually.");
        } else if (override == L"pinmame" && !selection->pinMameRomName.empty()) {
            applyDetection(&table, path, TableIntegration::Vpx,
                {kiki::native::table_script::RomRequirement::Required,
                 kiki::native::utf8(selection->pinMameRomName), detectedRom.candidates},
                L"Table type and its VPinMAME ROM were chosen manually.");
        } else if (override == L"vpx" || override == L"pinmame") {
            applyDetection(&table, path, TableIntegration::Vpx, {},
                           L"Table type was chosen manually.");
            // Only the ROM identification still comes from the script.
            if (detected) table.pinMameRom = detectedRom;
            else if (cached) table.pinMameRom = found->second.pinMameRom;
            else if (requested) checks.push_back({table.directory, path});
        } else if (detected && selection->detectedIntegration == L"vpmu") {
            applyDetection(&table, path, TableIntegration::Vpmu, detectedRom, inspectionDetail(TableIntegration::Vpmu));
        } else if (builtFromKikiGameFiles(table, selection)) {
            // An explicitly chosen conversion can use VPMU even in a folder with Kiki ROMs.
            if (requested && selection && selection->manualTableSelection && !detected && !cached) {
                applyDetection(&table, path, TableIntegration::Unknown, {}, L"Checking the table script...");
                checks.push_back({table.directory, path});
                continue;
            }
            applyDetection(&table, path, TableIntegration::Kiki,
                {kiki::native::table_script::RomRequirement::None, {}},
                L"This game was added from Kiki game files, so it runs as a Kiki table.");
        } else if (detected) {
            const auto integration = namedIntegration(selection->detectedIntegration);
            applyDetection(&table, path, integration, detectedRom,
                           inspectionDetail(integration));
        } else if (cached) {
            applyDetection(&table, path, found->second.integration,
                           found->second.pinMameRom, found->second.detail);
        } else {
            applyDetection(&table, path, TableIntegration::Unknown, {},
                           requested ? L"Checking the table script..." : L"Table type will be identified at launch.");
            if (requested) checks.push_back({table.directory, path});
        }
    }
    return checks;
}

static void rememberDetection(native::workbench::GameSelection &selection, const std::wstring &file,
                              TableIntegration integration, const native::table_script::PinMameRom &rom) {
    selection.detectedFile = file;
    selection.detectedIntegration = integrationName(integration);
    selection.detectedIntegrationRevision = detectorRevision;
    selection.detectedRomRequirement = romRequirementName(rom.requirement);
    selection.detectedRomName = native::wide(rom.name);
    selection.detectedRomCandidates = joinedCandidates(rom.candidates);
}

// Older libraries can have a saved file with no recorded controller.
// Resolve just that file when Play is requested, before choosing a launch route.
void identifyTableForLaunch(AppState *state) {
    const int index = selectedSimpleTableIndex(state);
    if (index < 0) return;
    auto &table = state->tables[index];
    if (cardLink(state, table)) return;
    const auto file = selectedTableFile(state, table);
    const auto *saved = gameSelection(state, table, false);
    // Keep cached badges while browsing offline. An older detector could
    // classify VPMU as PinMAME, so inspect that file once on Play.
    const bool stale = saved && table.integration == TableIntegration::Vpx &&
        !native::stern::isSpike1Profile(table.profileId) &&
        saved->detectedIntegrationRevision != detectorRevision &&
        samePath(saved->detectedFile, file) &&
        native::workbench::integrationOverrideForTable(saved, file).empty();
    if (table.integration != TableIntegration::Unknown && !stale) return;
    if (file.empty() || !kiki::native::regularFile(file)) return;
    if (!stale && !kiki::native::managed_vpx::resolvedTableProfileId(file, {}).empty()) {
        applyDetection(&table, file, TableIntegration::Kiki, {}, L"Configured Kiki table.");
    } else {
        namespace scripts = kiki::native::table_script;
        std::string script;
        std::wstring error;
        if (!scripts::read(state->paths.applicationDirectory, state->paths.dataRoot, file, &script, &error)) return;
        const auto integration = scripts::integrationFromScript(script);
        applyDetection(&table, file, integration, scripts::pinMameRomFromScript(script), inspectionDetail(integration));
        if (stale || integration == TableIntegration::Vpmu) {
            rememberDetection(*gameSelection(state, table, true), file, integration, table.pinMameRom);
            native::workbench::saveSettings(state->paths, state->workbench, nullptr);
        }
    }
    refreshSelectedTableReadiness(state);
}

void beginTableIntegrationScan(AppState *state) {
    if (!state || state->startupLoading || state->tableIntegrationsCurrent) return;
    state->tableIntegrationsCurrent = true;
    auto checks = applyKnownIntegrations(state);
    state->integrationRequests.clear();
    if (checks.empty() && state->installedTablesAwaitingLayout.empty() &&
        state->pendingCompanionTableChange.second.empty()) {
        state->tableIntegrationScan.cancel();
        refreshTableReadiness(state);
        return;
    }
    const auto paths = state->paths;
    state->tableIntegrationScan.request([checks = std::move(checks), paths](const auto &cancel) mutable {
        for (auto &check : checks) {
            if (cancel.load()) break;
            check.fingerprint = fingerprint(check.table);
            std::string script;
            if (kiki::native::table_script::read(paths.applicationDirectory, paths.dataRoot,
                    check.table, &script, &check.detail)) {
                check.integration = kiki::native::table_script::integrationFromScript(script);
                check.pinMameRom = kiki::native::table_script::pinMameRomFromScript(script);
                check.detail = inspectionDetail(check.integration);
                check.inspected = true;
            }
            if (check.inspected && check.fingerprint != fingerprint(check.table)) {
                check.integration = TableIntegration::Unknown;
                check.detail = L"The table script changed during inspection. Refresh the library to inspect it again.";
                check.inspected = false;
            }
        }
        return checks;
    });
}

void finishTableIntegrationScan(AppState *state) {
    // A Members installation must resolve its own state before SPIKE setup.
    if (state->tableAvailabilityCheck.busy() && (!state->installedTablesAwaitingLayout.empty() ||
            !state->pendingCompanionTableChange.second.empty())) return;
    try {
        auto result = state->tableIntegrationScan.take();
        if (!result) return;
        bool saved = false;
        for (auto &check : *result) {
            /* An inspected result is the tile's type from now on; a failed
             * read stays in the session cache so it does not retry on every
             * refresh, and is forgotten at the next start. */
            if (check.inspected) {
                for (auto &table : state->tables) {
                    if (!samePath(table.directory, check.directory)) continue;
                    auto *selection = gameSelection(state, table, true);
                    rememberDetection(*selection, check.table, check.integration, check.pinMameRom);
                    saved = true;
                    break;
                }
            }
            state->tableIntegrationCache[lowercase(check.table)] = std::move(check);
        }
        if (saved)
            kiki::native::workbench::saveSettings(state->paths, state->workbench, nullptr);
        auto installs = std::move(state->installedTablesAwaitingLayout);
        state->installedTablesAwaitingLayout.clear();
        if (!result->empty()) applyKnownIntegrations(state);
        refreshTableReadiness(state);
        refreshSimpleSelection(state);
        const auto change = std::move(state->pendingCompanionTableChange);
        state->pendingCompanionTableChange = {};
        if (!change.second.empty()) {
            const auto *selected = selectedSimpleTable(state);
            if (selected && selected->integration == TableIntegration::Kiki &&
                samePath(selectedTableFile(state, *selected), change.second))
                prepareCompanionsAfterTableChange(state, change.first, change.second);
        }
        // Provision the chosen table on installation so it can also run directly in VPX.
        if (const auto *table = selectedSimpleTable(state); table && table->integration == TableIntegration::Kiki &&
                (!change.second.empty() || !installs.empty())) {
            const auto file = selectedTableFile(state, *table);
            if (!file.empty() && (samePath(file, change.second) || std::any_of(installs.begin(), installs.end(),
                    [&](const auto &installed) { return samePath(file, installed); })))
                synchronizeSelectedGameState(state, GameStateUse::Prepare);
        }
        for (const auto &path : installs) {
            // Use the actual installed file, even if another game is now selected.
            const auto found = std::find_if(state->tables.begin(), state->tables.end(), [&](const auto &entry) {
                return samePath(entry.integrationTable, path);
            });
            if (found != state->tables.end() && found->integration != TableIntegration::Unknown)
                offerInstalledTableLayout(state, path, found->integration == TableIntegration::Kiki);
        }
    } catch (const std::exception &) {
        appendStatus(state, L"Table identification failed. Use Table type in the table's menu to choose its integration.");
        refreshRunInVpxAction(state);
    }
}

namespace {
/* The PinMAME choice needs a concrete set name. Offer the script's literal
 * game names when it declares several (a romset Select Case), else prompt
 * for the exact name. Returns false when the user cancels. */
bool choosePinMameRomName(AppState *state, const kiki::native::TableEntry &table,
                          const kiki::native::workbench::GameSelection *selection,
                          const std::wstring &path, std::wstring *name) {
    auto candidates = table.pinMameRom.candidates;
    if (candidates.empty() && selection && samePath(selection->detectedFile, path))
        candidates = splitCandidates(selection->detectedRomCandidates);
    std::wstring initial = selection ? selection->pinMameRomName : std::wstring();
    if (initial.empty() && selection && samePath(selection->detectedFile, path))
        initial = selection->detectedRomName;
    if (initial.empty()) initial = kiki::native::wide(table.pinMameRom.name);
    const int enterAnother = static_cast<int>(candidates.size()) + 1;
    if (!candidates.empty()) {
        std::vector<kiki::native::choice::Item> items;
        int preset = enterAnother;
        for (size_t index = 0; index < candidates.size(); ++index) {
            const auto value = kiki::native::wide(candidates[index]);
            if (value == initial) preset = static_cast<int>(index) + 1;
            items.push_back({static_cast<int>(index) + 1, value, L"ROM name from the table script"});
        }
        items.push_back({enterAnother, L"Another ROM name", L"Type the exact VPinMAME set name"});
        const int picked = kiki::native::choice::show(state->window, L"VPinMAME ROM",
            L"Choose the ROM set this table loads", L"", items, preset, dialogTheme(state));
        if (picked < 1) return false;
        if (picked < enterAnother) { *name = kiki::native::wide(candidates[picked - 1]); return true; }
    }
    kiki::native::text_entry::Options options;
    options.acceptLabel = L"Save ROM name";
    options.detail = L"The exact VPinMAME set name, as its ZIP is named - for example tz_94h.";
    options.emptyValueMessage = L"Enter the ROM set name.";
    options.problemWith = [](const std::wstring &value) -> std::wstring {
        if (value.empty()) return L"Enter the ROM set name.";
        return kiki::native::table_script::validRomName(kiki::native::utf8(value))
            ? std::wstring() : L"Use only letters, digits, '-' and '_'.";
    };
    std::wstring value;
    if (!kiki::native::text_entry::show(state->window, L"VPinMAME ROM",
            L"Enter the ROM set this table loads", initial, &value, dialogTheme(state), options))
        return false;
    *name = value;
    return true;
}
}

void chooseSelectedTableIntegration(AppState *state) {
    const auto *table = selectedSimpleTable(state);
    if (!table) return;
    const auto path = selectedTableFile(state, *table);
    if (path.empty()) { chooseTableFileForSelected(state); refreshSimpleSelection(state); return; }
    const auto *selection = gameSelection(state, *table, false);
    const auto override = kiki::native::workbench::integrationOverrideForTable(selection, path);
    const int selected = kiki::native::choice::show(state->window, L"Table type",
        L"Choose how this table runs", table->integrationDetail,
        {{1, L"Detect automatically", L"Read the active table script"},
         {2, L"Kiki table", L"Use Kiki game files and tools"},
         {3, L"Other table", L"Use its existing PinMAME controller or table script"},
         {4, L"PinMAME table", L"Name the VPinMAME ROM set when the script hides it"},
         {5, L"Scripting", L"Run in VPX without an external ROM, even if the script contains ROM-like identifiers"},
         {6, L"VPMU table", L"Use the VPMU plugin and its ROM sets in Visual Pinball"}},
        override == L"kiki" ? 2 : override == L"vpx" ? 3 : override == L"pinmame" ? 4
            : override == L"scripted" ? 5 : override == L"vpmu" ? 6 : 1, dialogTheme(state));
    if (selected < 1 || selected > 6) return;
    std::wstring pinMameRomName;
    if (selected == 4 && !choosePinMameRomName(state, *table, selection, path, &pinMameRomName))
        return;
    auto *saved = gameSelection(state, *table, true);
    const auto previous = *saved;
    saved->integrationOverrideFile = path;
    saved->integrationOverride = selected == 2 ? L"kiki" : selected == 3 ? L"vpx"
        : selected == 4 ? L"pinmame" : selected == 5 ? L"scripted" : selected == 6 ? L"vpmu" : L"";
    saved->pinMameRomName = pinMameRomName;
    if (selected == 1) {
        // Detect automatically re-reads the script once and saves the result.
        saved->detectedFile.clear();
        saved->detectedIntegration.clear();
        saved->detectedRomRequirement.clear();
        saved->detectedRomName.clear();
        saved->detectedRomCandidates.clear();
    }
    std::wstring error;
    if (!kiki::native::workbench::saveSettings(state->paths, state->workbench, &error)) {
        *saved = previous;
        kiki::native::notice::show(state->window, error.c_str(), L"Table type was not saved", MB_OK | MB_ICONERROR);
        return;
    }
    state->integrationRequests.push_back(table->directory);
    state->tableIntegrationCache.erase(lowercase(path));
    state->tableIntegrationsCurrent = false;
    refreshSimpleSelection(state);
}
} // namespace kiki::gadget_app
