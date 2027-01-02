#include "GameMaintenancePolicy.h"
#include "SavedLibrary.h"
#include "AddGameSourceChoices.h"
#include "modules/launchpad/dashboard/VpxNextStep.h"
#include <iostream>
#include "modules/game_library/inspection/ImportedProfile.h"
#include "modules/vpx/companion_files/CompanionFiles.h"
#include "modules/vpx/companion_files/TableSetupReview.h"

using namespace kiki;

namespace {
bool validSetupDefaults() {
    using native::table_setup_review::askForLayout;
    using native::inspect::canSelectImport;
    using native::companion_files::anotherTableInFolder;
    return !askForLayout({}, true) && askForLayout({}, false) && askForLayout(L"ask", true) &&
           !askForLayout(L"complete", true) && !askForLayout(L"deferred", false) &&
           !anotherTableInFolder(L"A/game.vpx", {L"A/Game.vpx", L"B/older.vpx"}, {}) &&
           anotherTableInFolder(L"A/game.vpx", {L"A/older.vpx"}, {}) &&
           anotherTableInFolder(L"A/game.vpx", {}, L"A/older.vpx") &&
           canSelectImport(false, true, true, L"game/1", {}, {}) &&
           canSelectImport(false, false, true, L"game/1", L"GAME/1", {}) &&
           !canSelectImport(true, true, true, L"game/1", {}, {}) &&
           !canSelectImport(false, false, true, L"game/1", L"game/2", {}) &&
           !canSelectImport(false, false, true, L"game/1", {}, L"Unreadable");
}

bool validSources() {
    using namespace gadget_app;
    using namespace add_game_sources;
    if (kikiOnlyGameCommand(kMaintainExtract) || !gameSettingLockedDuringRom(kMaintainExtract) ||
        !kikiOnlyGameCommand(kMaintainChooseRom)) return false;
    constexpr int choices[]{kAddGameDownload, kAddArchive, kAddSearchVps,
                            kAddExistingTable, IDCANCEL};
    static_assert(std::size(buttons) == std::size(choices));
    for (size_t i = 0; i < std::size(buttons); ++i) {
        const auto &a = buttons[i];
        if (a.id != IDCANCEL && (!a.mark || a.x != margin || a.width != full)) return false;
        if (i && a.id != IDCANCEL && a.y <= buttons[i-1].y) return false;
        if (a.id != choices[i] || findButton(a.id) != &a || a.x < margin || a.x + a.width > width - margin ||
            a.y < 0 || a.y + a.height > height - margin || a.height <= 0 || a.width <= 0) return false;
        for (size_t j = 0; j < i; ++j) {
            const auto &b = buttons[j];
            if (b.id == a.id || (a.x < b.x + b.width && b.x < a.x + a.width &&
                                 a.y < b.y + b.height && b.y < a.y + a.height)) return false;
        }
    }
    return !findButton(-1) && primary == kAddGameDownload;
}

bool validVpmuRoutes() {
    using namespace native::table_script;
    const std::string game = "Const cGameName = \"stle_113h\"\n";
    const std::string modern = game +
        "Set Controller = CreateObject(\"VPMU.Controller\") : Controller.GameName = cGameName";
    const std::string legacy = game + "LoadVPMALT \"\", \"spike2.vbs\", 3.61\n.GameName = cGameName";
    for (const auto &script : {modern, legacy}) {
        const auto rom = pinMameRomFromScript(script);
        if (integrationFromScript(script) != Integration::Vpmu ||
            rom.requirement != RomRequirement::Required || rom.name != "stle_113h") return false;
    }
    using native::game_readiness::forIntegration;
    return knownDetection(L"vpmu") && native::workbench::knownIntegrationOverride(L"vpmu") &&
        std::wstring_view(integrationLabel(Integration::Vpmu, RomRequirement::Required)) == L"VPMU" &&
        showIntegrationBadges({Integration::Vpmu}) &&
        integrationFromScript(modern + "\nLoadKiki profile") == Integration::Kiki &&
        integrationFromScript("Rem CreateObject(\"VPMU.Controller\")\nLoadEM") == Integration::Vpx &&
        integrationFromScript("LoadVPMAlt \"\", \"wpc.vbs\", 3.61") == Integration::Vpx &&
        integrationFromScript("LoadVPMALT \"\", \"CGC.vbs\", 3.61") == Integration::Vpmu &&
        integrationFromScript("GetPlugin(\"VPMU\")") == Integration::Vpmu &&
        pinMameRomFromScript("CreateObject(\"VPMU.Controller\")\n.GameName = prefix & suffix")
            .requirement == RomRequirement::Unknown &&
        forIntegration(Integration::Vpmu, false, true, false).vpx &&
        !forIntegration(Integration::Vpmu, true, false, true).ready();
}

bool validTableRoutes() {
    using namespace native::table_script;
    using native::game_readiness::forIntegration;
    using native::workbench::knownIntegrationOverride;
    if (knownDetection(L"retired") || knownIntegrationOverride(L"retired") ||
        !knownDetection(L"unknown") || !knownDetection(L"vpx") || !knownDetection(L"kiki") ||
        !knownIntegrationOverride(L"scripted") || !knownIntegrationOverride(L"pinmame") ||
        !knownIntegrationOverride(L"vpx") || !knownIntegrationOverride(L"kiki")) return false;
    const auto unknown = native::vpx_next_step::describe(true, false, true, false, false, true, false);
    const auto scanning = native::vpx_next_step::describe(true, false, true, false, false, true, true);
    if (std::wstring_view(unknown.label) != L"Launch in VPX" || unknown.install ||
        std::wstring_view(scanning.label) != L"Checking table...") return false;
    static_assert(launchDirectly(Integration::Unknown) && launchDirectly(Integration::Vpx) &&
                  launchDirectly(Integration::Vpmu) && !launchDirectly(Integration::Kiki));
    const std::string rom = "Const cGameName = \"demo_05\"\nLoadVPM 1, 2, 3";
    const auto requirement = pinMameRomFromScript(rom);
    return integrationFromScript("LoadKiki profile") == Integration::Kiki &&
           integrationFromScript("GetPlugin(\"ThirdParty\")") == Integration::Vpx &&
           integrationFromScript("ExecuteGlobal dynamicScript") == Integration::Unknown &&
           integrationFromScript("LoadEM") == Integration::Vpx &&
           integrationFromScript(rom) == Integration::Vpx &&
           requirement.requirement == RomRequirement::Required && requirement.name == "demo_05" &&
           !forIntegration(Integration::Unknown, true, true, true).ready() &&
           !forIntegration(Integration::Vpx, true, true, true, false).ready() &&
           forIntegration(Integration::Vpx, false, true, false, true).vpx &&
           forIntegration(Integration::Kiki, true, true, false).missingSidecar &&
           forIntegration(Integration::Kiki, true, false, false).rom;
}
} // namespace

int main() {
    if (!validSetupDefaults()) return 17;
    if (!validSources()) return 14;
    if (!validTableRoutes()) return 15;
    if (!validVpmuRoutes()) return 16;
    using gadget_app::savedLibraryEntry;
    native::workbench::Settings settings;
    const std::wstring folder = LR"(Z:\Offline\Example)";
    auto &first = settings.gameSelections.emplace_back();
    first.identity = L"example";
    first.tableFile = folder + LR"(\Chosen.vpx)";
    first.romRoot = LR"(Z:\Offline\External\game.zip)";
    auto card = savedLibraryEntry(folder, settings);
    if (card.title != L"Example" || card.tableFiles.size() != 1 ||
        card.tableFiles.front() != first.tableFile || card.standaloneExtractedRoot ||
        card.extractedRomRoots.size() != 1 || card.extractedRomRoots.front() != first.romRoot) return 1;
    auto routes = gadget_app::configuredRoutes(first.romRoot, first.tableFile);
    if (!routes.rom || !routes.vpx || routes.missingSidecar ||
        gadget_app::configuredRoutes({}, {}).ready() ||
        gadget_app::configuredRoutes({}, first.tableFile).rom ||
        gadget_app::configuredRoutes(first.romRoot, {}).vpx) return 2;
    if (gadget_app::libraryArtworkPath(card, &first, L"chosen.png", {}) != L"chosen.png" ||
        gadget_app::libraryArtworkPath(card, &first, {},
            {{gadget_app::libraryArtworkKey(first.romRoot), L"saved.png"}}) != L"saved.png") return 3;
    first.identity = L"machine_le/1.02";
    card = savedLibraryEntry(folder, settings);
    if (card.profileId != L"MACHINE_LE/1.02" || card.tableFiles.empty()) return 4;
    first.tableFile.clear();
    first.romRoot = folder;
    card = savedLibraryEntry(folder, settings);
    if (!card.standaloneExtractedRoot || !card.tableFiles.empty()) return 5;
    if (!savedLibraryEntry(folder + L"2", settings).profileId.empty()) return 6;
    first.romRoot = LR"(Z:\External\Other.zip)";
    first.libraryDirectory = folder;
    if (savedLibraryEntry(folder, settings).profileId != L"MACHINE_LE/1.02") return 7;
    first.libraryDirectory.clear();
    first.romRoot = folder + LR"(\images\a.zip)";
    auto &other = settings.gameSelections.emplace_back();
    other.identity = L"other/1.0";
    other.romRoot = folder + LR"(\images\b.zip)";
    if (!savedLibraryEntry(folder, settings).extractedRomRoots.empty()) return 8;
    const auto empty = savedLibraryEntry(LR"(Z:\Offline\Empty)", settings);
    if (empty.title != L"Empty" || !empty.extractedRomRoots.empty() || !empty.tableFiles.empty()) return 9;
    const auto legacyPlay = native::vpx_next_step::describe(true, false, true, true, false, true, false);
    if (std::wstring_view(legacyPlay.label) != L"Launch in VPX" || legacyPlay.install) return 13;
    std::cout << "Saved library choices, artwork, offline routes and legacy keys passed\n";
}
