#pragma once

#include "Workbench.h"
#include "../discovery/GameDiscovery.h"

#include <algorithm>
#include <filesystem>

namespace kiki::native::workbench {

struct TableFolderSyncPlan {
    Settings settings;
    size_t reconnected = 0, added = 0, unchanged = 0;
    std::vector<std::wstring> ambiguous;
};

inline bool sameSyncPath(const std::wstring &left, const std::wstring &right) {
    return _wcsicmp(std::filesystem::path(left).lexically_normal().c_str(),
                    std::filesystem::path(right).lexically_normal().c_str()) == 0;
}

inline std::wstring syncFolderName(const std::wstring &directory) {
    auto path = std::filesystem::path(directory).lexically_normal();
    if (path.filename().empty()) path = path.parent_path();
    return path.filename().wstring();
}

// Replace a complete directory prefix, never a similarly named sibling.
inline void reconnectPath(std::wstring &path, const std::wstring &from,
                          const std::wstring &to) {
    if (path.empty()) return;
    const auto oldRoot = std::filesystem::path(from).lexically_normal();
    const auto current = std::filesystem::path(path).lexically_normal();
    auto old = oldRoot.begin(), part = current.begin();
    for (; old != oldRoot.end(); ++old, ++part)
        if (part == current.end() || _wcsicmp(old->c_str(), part->c_str()) != 0) return;
    auto replacement = std::filesystem::path(to);
    for (; part != current.end(); ++part) replacement /= *part;
    path = replacement.wstring();
}

// An explicit one-time relocation also works after a copy, while the old
// directory still exists. Duplicate folder names are never guessed or merged.
inline TableFolderSyncPlan planTableFolderSync(
    const Settings &settings, const std::vector<TableEntry> &tables,
    const std::wstring &selectedRoot = {}) {
    TableFolderSyncPlan plan;
    plan.settings = settings;
    for (const auto &table : tables) {
        std::vector<std::wstring> matches;
        const bool movedFlatRoot = !selectedRoot.empty() && !settings.tablesRoot.empty() &&
            sameSyncPath(table.directory, selectedRoot);
        for (const auto &saved : settings.tableDirectories)
            if ((movedFlatRoot && sameSyncPath(saved, settings.tablesRoot)) ||
                _wcsicmp(syncFolderName(saved).c_str(), syncFolderName(table.directory).c_str()) == 0)
                matches.push_back(saved);
        const bool alreadyRegistered = std::any_of(matches.begin(), matches.end(),
            [&](const auto &saved) { return sameSyncPath(saved, table.directory); });
        const auto targetsWithName = std::count_if(tables.begin(), tables.end(), [&](const auto &candidate) {
            return _wcsicmp(syncFolderName(candidate.directory).c_str(),
                            syncFolderName(table.directory).c_str()) == 0;
        });
        if (matches.size() > 1 || targetsWithName > 1) {
            plan.ambiguous.push_back(table.directory);
            continue;
        }
        if (alreadyRegistered) { ++plan.unchanged; continue; }
        if (matches.empty()) {
            plan.settings.tableDirectories.push_back(table.directory);
            GameSelection selection;
            selection.identity = table.profileId.empty() ? table.title : table.profileId;
            if (table.tableFiles.size() == 1) selection.tableFile = table.tableFiles.front();
            if (!findGameSelection(plan.settings, selection.identity))
                plan.settings.gameSelections.push_back(std::move(selection));
            ++plan.added;
            continue;
        }
        const auto &from = matches.front();
        for (auto &directory : plan.settings.tableDirectories)
            if (sameSyncPath(directory, from)) directory = table.directory;
        for (auto &selection : plan.settings.gameSelections) {
            const auto previousTable = selection.tableFile;
            reconnectPath(selection.tableFile, from, table.directory);
            reconnectPath(selection.romRoot, from, table.directory);
            reconnectPath(selection.integrationOverrideFile, from, table.directory);
            reconnectPath(selection.detectedFile, from, table.directory);
            // This cache contains a filename and timestamp, not a path alone.
            if (selection.tableFile != previousTable) selection.ignoredNewerTable.clear();
            if (selection.tableFile != previousTable &&
                _wcsicmp(selection.identity.c_str(), syncFolderName(from).c_str()) == 0)
                selection.identity = table.profileId.empty() ? table.title : table.profileId;
        }
        for (auto &preference : plan.settings.dashboardPreferences) {
            reconnectPath(preference.directory, from, table.directory);
            reconnectPath(preference.artworkPath, from, table.directory);
        }
        for (auto &preference : plan.settings.companionFolderPreferences)
            reconnectPath(preference.directory, from, table.directory);
        ++plan.reconnected;
    }
    return plan;
}

} // namespace kiki::native::workbench
