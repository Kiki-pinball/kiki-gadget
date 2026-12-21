#include "Workbench.h"
#include "modules/game_import/archive/rom_set/RomSet.h"

#include <algorithm>
#include <filesystem>

namespace fs = std::filesystem;

namespace kiki::native::workbench {
namespace {

bool sameName(const std::wstring &left, const std::wstring &right) {
    return _wcsicmp(left.c_str(), right.c_str()) == 0;
}

// Only table files can follow the same leaf or the sole candidate.
std::wstring relocatedPath(const std::wstring &stale,
                           const std::vector<std::wstring> &candidates) {
    const std::wstring leaf = fs::path(stale).filename().wstring();
    std::wstring named;
    for (const std::wstring &candidate : candidates) {
        if (!sameName(fs::path(candidate).filename().wstring(), leaf)) continue;
        if (!named.empty()) return {};  // Ambiguous; leave the choice to the user.
        named = candidate;
    }
    if (!named.empty()) return named;
    return candidates.size() == 1 ? candidates.front() : std::wstring();
}

// A folder title cannot identify which release the player chose. Compare the
// old installation name with the new root's contents, never its filename.
bool matchesSavedRelease(const std::wstring &saved, const std::wstring &profile,
                         const inspect::RootReport &root) {
    const auto &id = root.identity;
    if ((root.kind != "merged" && root.kind != "rom_set") ||
        root.layoutStatus != "complete" || !root.issues.empty() ||
        root.runtime.gameBinary.empty() || id.gameId.empty() || id.version.empty())
        return false;
    const std::wstring game(id.gameId.begin(), id.gameId.end());
    const std::wstring version(id.version.begin(), id.version.end());
    if (!profile.empty() && !sameName(profile, game + L"/" + version)) return false;
    const auto leaf = fs::path(saved).filename().wstring();
    const auto release = game + L"-" + version;
    if (sameName(leaf, release) || sameName(leaf, release + L".zip")) return true;
    rom_set::SetName set;
    return rom_set::setNameForPath(saved, &set) && set.gameDirectory == id.gameId &&
           set.gameDirectory == id.titleDirectory && set.version == id.version;
}

GameSelection *uniqueSelection(Settings &settings, const std::wstring &identity) {
    GameSelection *match = nullptr;
    for (auto &selection : settings.gameSelections) {
        if (!sameName(selection.identity, identity)) continue;
        if (match) return nullptr;
        match = &selection;
    }
    return match;
}

}  // namespace

std::wstring integrationOverrideForTable(const GameSelection *selection,
                                        const std::wstring &table) {
    if (!selection || table.empty() || selection->integrationOverrideFile.empty()) return {};
    const auto saved = fs::path(selection->integrationOverrideFile).lexically_normal().wstring();
    const auto selected = fs::path(table).lexically_normal().wstring();
    return sameName(saved, selected) ? selection->integrationOverride : std::wstring();
}

std::vector<std::wstring> repairGameSelectionPaths(
    Settings *settings, const std::vector<DiscoveredGamePaths> &games, bool repairTableFiles,
    const std::atomic_bool *cancel) {
    std::vector<std::wstring> repairs;
    if (!settings) return repairs;
    for (const DiscoveredGamePaths &game : games) {
        if (cancel && cancel->load()) break;
        auto *selection = uniqueSelection(*settings, game.identity);
        if (!selection) continue;
        const auto controller = integrationOverrideForTable(selection, selection->tableFile);
        if (repairTableFiles && !selection->tableFile.empty() &&
            !regularFile(selection->tableFile)) {
            const std::wstring replacement =
                relocatedPath(selection->tableFile, game.tableFiles);
            const bool bound = selection->manualTableSelection || !controller.empty();
            if (!replacement.empty() && (!bound ||
                sameName(fs::path(replacement).filename().wstring(),
                         fs::path(selection->tableFile).filename().wstring()))) {
                repairs.push_back(L"Table  " +
                                  selection->tableFile + L" -> " + replacement);
                if (sameName(selection->integrationOverrideFile,
                             selection->tableFile) &&
                    !selection->integrationOverrideFile.empty())
                    selection->integrationOverrideFile = replacement;
                // The saved inspection describes the same file at its new
                // path; following it avoids one needless re-inspection.
                if (sameName(selection->detectedFile, selection->tableFile) &&
                    !selection->detectedFile.empty())
                    selection->detectedFile = replacement;
                selection->ignoredNewerTable.clear();
                selection->tableFile = replacement;
            }
        }
        if (selection->romRoot.empty() || game.extractedRomRoots.size() != 1) continue;
        if (!controller.empty() && !sameName(controller, L"kiki")) continue;
        // Do not mistake an access error or a broken link for a missing root.
        std::error_code error;
        if (fs::symlink_status(selection->romRoot, error).type() != fs::file_type::not_found)
            continue;
        const auto &replacement = game.extractedRomRoots.front();
        if (sameName(selection->romRoot, replacement) ||
            !matchesSavedRelease(selection->romRoot, game.profileId, inspect::inspectRoot(replacement)))
            continue;
        repairs.push_back(L"ROM  " + selection->romRoot + L" -> " + replacement);
        selection->romRoot = replacement;
    }
    return repairs;
}

bool removeGameSelection(Settings *settings, std::wstring_view identity) {
    if (!settings || identity.empty()) return false;
    const std::wstring wanted(identity);
    const auto removed = std::remove_if(
        settings->gameSelections.begin(), settings->gameSelections.end(),
        [&](const GameSelection &saved) {
            return _wcsicmp(saved.identity.c_str(), wanted.c_str()) == 0;
        });
    if (removed == settings->gameSelections.end()) return false;
    settings->gameSelections.erase(removed, settings->gameSelections.end());
    return true;
}

}  // namespace kiki::native::workbench
