#include "SavedLibrary.h"
#include "modules/launchpad/dashboard/VpxNextStep.h"
#include <iostream>

using namespace kiki;

int main() {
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
