#pragma once

#include "LibraryArtwork.h"
#include "modules/runtime/readiness/GameReadiness.h"

namespace kiki::gadget_app {

// The registry and the last choices are sufficient to draw a card, including
// when the drive holding the games is offline. Never probe a game path here.
inline native::TableEntry savedLibraryEntry(const std::wstring &directory,
                                            const native::workbench::Settings &settings) {
    namespace fs = std::filesystem;
    native::TableEntry table;
    table.directory = directory;
    const auto folder = fs::path(directory).lexically_normal();
    table.title = (folder.has_filename() ? folder : folder.parent_path()).filename().wstring();
    const auto key = libraryArtworkKey(directory);
    const auto *saved = native::workbench::findGameSelection(settings, table.title);
    // Older profile-keyed choices have no registry key. Use an unambiguous
    // path association, without substituting another installation's ROM.
    const native::workbench::GameSelection *legacy = nullptr;
    bool ambiguous = false;
    for (const auto &choice : settings.gameSelections) {
        if (!choice.libraryDirectory.empty()) {
            if (libraryArtworkKey(choice.libraryDirectory) == key) {
                saved = &choice;
                break;
            }
            continue;
        }
        if (saved || choice.identity.find(L'/') == std::wstring::npos) continue;
        const auto root = libraryArtworkKey(choice.romRoot);
        if (libraryArtworkKey(fs::path(choice.tableFile).parent_path().wstring()) == key ||
            root == key || root.rfind(key + L"\\", 0) == 0) {
            if (legacy) ambiguous = true;
            legacy = &choice;
        }
    }
    if (!saved && !ambiguous) saved = legacy;
    if (!saved) return table;
    if (saved->identity.find(L'/') != std::wstring::npos) {
        table.profileId = saved->identity;
        const auto slash = table.profileId.find(L'/');
        std::transform(table.profileId.begin(), table.profileId.begin() + slash,
                       table.profileId.begin(), [](wchar_t ch) { return std::towupper(ch); });
    }
    if (!saved->tableFile.empty()) table.tableFiles.push_back(saved->tableFile);
    if (!saved->romRoot.empty()) {
        table.extractedRomRoots.push_back(saved->romRoot);
        table.standaloneExtractedRoot = libraryArtworkKey(saved->romRoot) == key;
    }
    return table;
}

// A configured route lets the user try it. Only an actual launch establishes
// whether its files, runtime and save location are usable.
inline native::game_readiness::State configuredRoutes(const std::wstring &rom,
                                                      const std::wstring &file) {
    return {!rom.empty(), !file.empty()};
}

} // namespace kiki::gadget_app
