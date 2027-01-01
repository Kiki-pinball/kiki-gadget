#include "TableFolderSync.h"
#include "app/GamePreparationPaths.h"

#include <cstdio>

namespace native = kiki::native;
namespace workbench = native::workbench;

namespace {
int failures = 0;
int inspections = 0;
native::inspect::RootReport candidate;

void expect(bool ok, const char *label) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", label);
        ++failures;
    }
}

const std::wstring tableState = LR"(D:\Custom saves\sample_le-1.02.0)";

void testSharedRomState() {
    native::LaunchSettings launch;
    launch.profileId = L"SAMPLE_LE/1.02.0";
    workbench::GameSelection game;
    game.runtimeOverrides.topper = 1;
    game.showStartupMessages = false;
    for (const auto *rom : {L"sample_102h.zip", L"sample_102h_mix.zip", L"sample_102h_mix_2.zip",
                            LR"(F:\Moved\SAMPLE_102H_MIX.ZIP)", L"sample_le-1.02.0.zip", L"My Edition.zip"}) {
        game.romRoot = launch.gamePath = rom;
        launch.spike2RomSet = true;
        launch.statePath = L"fallback";
        const auto paths = kiki::gadget_app::gamePreparationPaths(L"Table.vpx", launch.profileId, launch);
        paths.useMatchingTableState(launch);
        expect(paths.state == tableState && launch.statePath == tableState,
               "stock and modified ZIPs use the same configured saves");
        expect(paths.useSelectedRom, "pass the selected SPIKE 2 ZIP to VPX");
        expect(game.runtimeOverrides.topper == 1 && !workbench::gameShowsStartupMessages(&game),
               "changing the ROM leaves table preferences intact");
    }
    launch.gamePath = L"sample_102h_mix.zip";
    launch.statePath = L"fallback";
    const auto other = kiki::gadget_app::gamePreparationPaths(L"Table.vpx", L"SAMPLE_LE/1.03.0", launch);
    other.useMatchingTableState(launch);
    expect(other.useSelectedRom && other.profile == launch.profileId && launch.statePath == tableState,
           "a nearby release uses the selected installation's saves");
    expect(!kiki::gadget_app::gamePreparationPaths(L"Table.vpx", L"OTHER/1.02.0", launch).useSelectedRom,
           "a different table model keeps its own image");
    launch.spike2RomSet = false;
    launch.gamePath = L"sample_le-1.02.0";
    expect(!kiki::gadget_app::gamePreparationPaths(L"Table.vpx", launch.profileId, launch).useSelectedRom,
           "an extracted root keeps its normal lookup");
    const auto standalone = kiki::gadget_app::gamePreparationPaths({}, {}, launch);
    expect(!standalone.forTable && standalone.state == launch.statePath,
           "a standalone ROM keeps its normal state path");
}

struct Fixture {
    workbench::Settings settings;
    native::TableEntry table;

    Fixture() {
        settings.tablesRoot = L"Library";
        table.directory = L"Library\\Example";
        table.title = L"Example";
        table.tableFiles = {L"Library\\Example\\alternate.vpx"};
        table.extractedRomRoots = {L"Library\\Example\\kiki\\images\\renamed"};
        settings.tableDirectories = {table.directory};
        auto &selection = settings.gameSelections.emplace_back();
        selection.identity = L"example";
        selection.romRoot = L"Library\\Example\\kiki\\images\\sample_le-1.02.0";
        selection.tableFile = L"Library\\Example\\manual.vpx";
        selection.manualTableSelection = true;
        selection.integrationOverrideFile = selection.tableFile;
        selection.integrationOverride = L"kiki";
        selection.runtimeOverrides.topper = 0;
        candidate = {};
        candidate.kind = "merged";
        candidate.layoutStatus = "complete";
        candidate.identity.gameId = candidate.identity.titleDirectory = "sample_le";
        candidate.identity.version = "1.02.0";
        candidate.runtime.gameBinary = "games/sample_le/game";
        inspections = 0;
    }

    auto plan() const { return workbench::planTableFolderSync(settings, {table}, settings.tablesRoot); }
    workbench::GameSelection &saved() { return settings.gameSelections.front(); }
};
} // namespace

// Synthetic inspected metadata keeps the planner test independent of game data.
namespace kiki::native {
namespace managed_vpx {
std::wstring resolvedTableProfileId(const std::wstring &, const std::wstring &fallback) { return fallback; }
std::wstring resolvedTableStatePath(const std::wstring &, const std::wstring &, bool) { return tableState; }
} // namespace managed_vpx
bool regularFile(const std::wstring &) { return false; }
namespace inspect {
RootReport inspectRoot(const std::wstring &path, InspectionDepth depth) {
    ++inspections;
    expect(depth == InspectionDepth::Identity, "bounded identity inspection");
    candidate.path = path;
    return candidate;
}
} // namespace inspect
} // namespace kiki::native

int main() {
    testSharedRomState();
    Fixture f;
    const auto original = f.saved().romRoot;
    const auto preview = f.plan();
    expect(preview.hasChanges() && preview.folderChanges.empty() && preview.unchanged == 1 &&
           preview.repairs.size() == 1, "repair in an unchanged folder reaches confirmation");
    expect(f.saved().romRoot == original && inspections == 1, "preview or cancellation leaves preferences alone");
    const auto &next = preview.settings.gameSelections.front();
    expect(next.romRoot == f.table.extractedRomRoots.front() && next.tableFile == f.saved().tableFile &&
           next.manualTableSelection && next.integrationOverrideFile == f.saved().integrationOverrideFile &&
           next.integrationOverride == L"kiki" && next.runtimeOverrides.topper == 0 &&
           preview.settings.tablesRoot == f.settings.tablesRoot, "only the missing ROM path changes");
    f.settings.showFps = false;
    const auto live = f.plan();
    expect(preview.sameChanges(live) && !live.settings.showFps, "retain unrelated edits during review");
    workbench::TableFolderSyncResult review;
    review.snapshot = f.settings;
    review.plan = live;
    auto settings = f.settings;
    expect(!review.applyTo(settings), "unconfirmed plan cannot change settings");
    review.confirmed = true;
    settings.gameSelections.front().runtimeOverrides.topper = 1;
    settings.showFps = true;
    expect(review.applyTo(settings) && settings.showFps &&
           settings.gameSelections.front().runtimeOverrides.topper == 1 &&
           settings.gameSelections.front().romRoot == next.romRoot, "commit only reviewed paths");
    expect(!review.applyTo(settings), "reject changed choices");
    settings = f.settings;
    settings.gameSelections.front().integrationOverride = L"pinmame";
    expect(!review.applyTo(settings), "controller changed during confirmation");
    review.changed = true;
    settings = f.settings;
    expect(!review.applyTo(settings) && settings.gameSelections.front().romRoot == original,
           "last-minute candidate change");
    std::atomic_bool cancel{true};
    expect(!workbench::planTableFolderSync(f.settings, {f.table}, f.settings.tablesRoot, &cancel).hasChanges(),
           "cancelled scan");
    candidate.identity.version = "1.03.0";
    expect(!preview.sameChanges(f.plan()) && !f.plan().hasChanges(), "release changed during review");

    f = Fixture{};
    f.saved().romRoot = L"Library\\Example\\kiki\\images\\tmnt_le-1.02.0.zip";
    candidate.kind = "rom_set";
    candidate.identity.gameId = "tmnt_le";
    candidate.identity.titleDirectory = "turtles_le";
    candidate.runtime.gameBinary = "game";
    f.table.extractedRomRoots = {L"Library\\Example\\kiki\\images\\turtles_le-1.02.0.zip"};
    expect(f.plan().repairs.size() == 1, "canonical ZIP to game directory alias");
    f.saved().romRoot = f.table.extractedRomRoots.front();
    f.table.extractedRomRoots = {L"Library\\Example\\kiki\\images\\tmnt_le-1.02.0"};
    candidate.kind = "merged";
    expect(f.plan().repairs.size() == 1, "alias ZIP to extracted folder");
    candidate.identity.version = "1.02.1";
    expect(!f.plan().hasChanges(), "profile version mismatch");
    candidate.identity.version = "1.02.0";
    candidate.identity.gameId = "tmnt_pro";
    expect(!f.plan().hasChanges(), "filename alone cannot override the inspected model");

    f = Fixture{};
    candidate.identity.gameId = candidate.identity.titleDirectory = "sample_pro";
    expect(!f.plan().hasChanges(), "different model at the same version");
    f = Fixture{};
    candidate.layoutStatus = "incomplete";
    expect(!f.plan().hasChanges(), "invalid candidate");
    f = Fixture{};
    f.saved().identity = f.table.profileId = L"SAMPLE_LE/1.03.0";
    expect(!f.plan().hasChanges(), "conflicting table profile");
    f = Fixture{};
    f.saved().romRoot = L"Library\\Example\\old";
    expect(!f.plan().hasChanges(), "unidentified old release");
    f = Fixture{};
    f.table.extractedRomRoots.push_back(L"Library\\Example\\other");
    expect(!f.plan().hasChanges() && !inspections, "multiple candidates");
    expect(!preview.sameChanges(f.plan()), "candidate added during confirmation");
    f = Fixture{};
    auto other = f.table;
    other.directory = L"Copy\\Example";
    const auto duplicate = workbench::planTableFolderSync(f.settings, {f.table, other});
    expect(!duplicate.hasChanges() && duplicate.ambiguous.size() == 2 && !inspections, "ambiguous folders");
    f = Fixture{};
    f.saved().integrationOverride = L"pinmame";
    expect(!f.plan().hasChanges() && !inspections, "explicit non-Kiki controller");
    f = Fixture{};
    f.saved().romRoot = std::filesystem::current_path().wstring();
    expect(!f.plan().hasChanges() && !inspections, "existing root");
    f.saved().romRoot.clear();
    expect(!f.plan().hasChanges() && !inspections, "no saved choice");
    f = Fixture{};
    f.settings.gameSelections.push_back(f.saved());
    expect(!f.plan().hasChanges() && !inspections, "duplicate saved identity");
    f = Fixture{};
    f.saved().identity = f.table.profileId = L"SAMPLE_LE/1.02.0";
    expect(f.plan().hasChanges(), "exact table profile");
    other = f.table;
    other.title = L"Another";
    other.directory = L"Library\\Another";
    f.settings.tableDirectories.push_back(other.directory);
    expect(!workbench::planTableFolderSync(f.settings, {f.table, other}).hasChanges(),
           "different folders with the same profile");
    f = Fixture{};
    f.settings.tableDirectories.clear();
    f.settings.gameSelections.clear();
    auto added = f.plan();
    expect(added.hasChanges() && added.added == 1 && added.repairs.empty(),
           "existing add-folder path still works");
    return failures ? 1 : 0;
}
