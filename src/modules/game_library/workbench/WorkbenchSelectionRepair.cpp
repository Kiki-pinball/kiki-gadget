#include "Workbench.h"

#include <algorithm>
#include <filesystem>

namespace fs = std::filesystem;

namespace kiki::native::workbench {
namespace {

bool sameName(const std::wstring &left, const std::wstring &right) {
    return _wcsicmp(left.c_str(), right.c_str()) == 0;
}

/* The rediscovered path a stale saved path moves to: the candidate carrying
 * the same leaf name first (the rename moved the folder, not the file), and
 * otherwise the folder's only candidate — mirroring how an empty selection
 * already adopts a game's single table file or extracted root. */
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

}  // namespace

std::wstring integrationOverrideForTable(const GameSelection *selection,
                                        const std::wstring &table) {
    if (!selection || table.empty() || selection->integrationOverrideFile.empty()) return {};
    const auto saved = fs::path(selection->integrationOverrideFile).lexically_normal().wstring();
    const auto selected = fs::path(table).lexically_normal().wstring();
    return sameName(saved, selected) ? selection->integrationOverride : std::wstring();
}

std::vector<std::wstring> repairGameSelectionPaths(
    Settings *settings, const std::vector<DiscoveredGamePaths> &games) {
    std::vector<std::wstring> repairs;
    if (!settings) return repairs;
    for (const DiscoveredGamePaths &game : games) {
        const auto selection = std::find_if(
            settings->gameSelections.begin(), settings->gameSelections.end(),
            [&](const GameSelection &saved) {
                return _wcsicmp(saved.identity.c_str(),
                                game.identity.c_str()) == 0;
            });
        if (selection == settings->gameSelections.end()) continue;
        if (!selection->tableFile.empty() &&
            !regularFile(selection->tableFile)) {
            const std::wstring replacement =
                relocatedPath(selection->tableFile, game.tableFiles);
            if (!replacement.empty() && (!selection->manualTableSelection ||
                sameName(fs::path(replacement).filename().wstring(),
                         fs::path(selection->tableFile).filename().wstring()))) {
                repairs.push_back(L"[tables] repaired saved table file " +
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
                selection->tableFile = replacement;
            }
        }
        // A ROM root is an extracted folder or a self-contained set file.
        if (!selection->romRoot.empty() &&
            !directoryExists(selection->romRoot) &&
            !regularFile(selection->romRoot)) {
            const std::wstring replacement =
                relocatedPath(selection->romRoot, game.extractedRomRoots);
            if (!replacement.empty()) {
                repairs.push_back(L"[tables] repaired saved ROM root " +
                                  selection->romRoot + L" -> " + replacement);
                selection->romRoot = replacement;
            }
        }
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
