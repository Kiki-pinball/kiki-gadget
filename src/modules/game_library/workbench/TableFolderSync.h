#pragma once

#include "Workbench.h"
#include "../discovery/GameDiscovery.h"

#include <algorithm>
#include <filesystem>
#include <tuple>
#include <utility>

namespace kiki::native::workbench {

struct TableFolderSyncPlan {
    Settings settings;
    size_t reconnected = 0, added = 0, unchanged = 0;
    std::vector<std::wstring> ambiguous;
    std::vector<std::pair<std::wstring, std::wstring>> folderChanges;
    std::vector<std::wstring> repairs;

    bool hasChanges() const { return !folderChanges.empty() || !repairs.empty(); }
    bool sameChanges(const TableFolderSyncPlan &other) const {
        return folderChanges == other.folderChanges && repairs == other.repairs;
    }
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

inline void reconnectPreferences(Settings &settings, const std::wstring &from, const std::wstring &to) {
    for (auto &preference : settings.dashboardPreferences) {
        reconnectPath(preference.directory, from, to);
        reconnectPath(preference.artworkPath, from, to);
    }
    for (auto &preference : settings.companionFolderPreferences)
        reconnectPath(preference.directory, from, to);
}

// An explicit one-time relocation also works after a copy, while the old
// directory still exists. Duplicate folder names are never guessed or merged.
inline TableFolderSyncPlan planTableFolderSync(
    const Settings &settings, const std::vector<TableEntry> &tables,
    const std::wstring &selectedRoot = {}, const std::atomic_bool *cancel = nullptr) {
    TableFolderSyncPlan plan;
    plan.settings = settings;
    std::vector<DiscoveredGamePaths> games;
    const auto identity = [](const TableEntry &table) -> const std::wstring & {
        return table.profileId.empty() ? table.title : table.profileId;
    };
    for (const auto &table : tables) {
        if (cancel && cancel->load()) return {};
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
        // A registered folder can have a moved ROM even when no folder moved.
        // Different folders can also share a profile, hence the second check.
        if (!matches.empty() && !identity(table).empty() &&
            std::count_if(tables.begin(), tables.end(), [&](const auto &entry) {
                return _wcsicmp(identity(entry).c_str(), identity(table).c_str()) == 0;
            }) == 1)
            games.push_back({identity(table), table.tableFiles, table.extractedRomRoots, table.profileId});
        if (alreadyRegistered) { ++plan.unchanged; continue; }
        if (matches.empty()) {
            plan.folderChanges.emplace_back(L"", table.directory);
            plan.settings.tableDirectories.push_back(table.directory);
            GameSelection selection;
            selection.identity = identity(table);
            selection.libraryDirectory = table.directory;
            if (table.tableFiles.size() == 1) selection.tableFile = table.tableFiles.front();
            if (!findGameSelection(plan.settings, selection.identity, table.directory))
                plan.settings.gameSelections.push_back(std::move(selection));
            ++plan.added;
            continue;
        }
        const auto &from = matches.front();
        plan.folderChanges.emplace_back(from, table.directory);
        for (auto &directory : plan.settings.tableDirectories)
            if (sameSyncPath(directory, from)) directory = table.directory;
        for (auto &selection : plan.settings.gameSelections) {
            if (!selection.libraryDirectory.empty() && sameSyncPath(selection.libraryDirectory, from))
                selection.libraryDirectory = table.directory;
            const auto previousTable = selection.tableFile;
            reconnectPath(selection.tableFile, from, table.directory);
            reconnectPath(selection.romRoot, from, table.directory);
            reconnectPath(selection.integrationOverrideFile, from, table.directory);
            reconnectPath(selection.detectedFile, from, table.directory);
            // This cache contains a filename and timestamp, not a path alone.
            if (selection.tableFile != previousTable) selection.ignoredNewerTable.clear();
            if (selection.tableFile != previousTable &&
                _wcsicmp(selection.identity.c_str(), syncFolderName(from).c_str()) == 0)
                selection.identity = identity(table);
        }
        reconnectPreferences(plan.settings, from, table.directory);
        ++plan.reconnected;
    }
    plan.repairs = repairGameSelectionPaths(&plan.settings, games, !plan.folderChanges.empty(), cancel);
    return plan;
}

// The worker inspects the filesystem both before and after confirmation.
// Only the paths it reviewed can be applied. Other preferences may have
// changed while the owner window was disabled and must stay current.
inline bool sameSyncInputs(const Settings &a, const Settings &b) {
    if (a.tablesRoot != b.tablesRoot || a.tableDirectories != b.tableDirectories ||
        a.gameSelections.size() != b.gameSelections.size()) return false;
    const auto key = [](const GameSelection &s) {
        return std::tie(s.identity, s.tableFile, s.romRoot, s.manualTableSelection,
                        s.integrationOverrideFile, s.integrationOverride, s.detectedFile);
    };
    for (size_t i = 0; i < a.gameSelections.size(); ++i)
        if (key(a.gameSelections[i]) != key(b.gameSelections[i])) return false;
    return true;
}

struct TableFolderSyncResult {
    Settings snapshot;
    TableFolderSyncPlan plan;
    std::wstring error;
    size_t count = 0;
    bool confirmed = false, changed = false;

    bool applyTo(Settings &live) const {
        if (!confirmed || changed || !error.empty() || !sameSyncInputs(snapshot, live) ||
            plan.settings.gameSelections.size() < live.gameSelections.size()) return false;
        live.tableDirectories = plan.settings.tableDirectories;
        for (const auto &[from, to] : plan.folderChanges)
            if (!from.empty()) reconnectPreferences(live, from, to);
        for (size_t i = 0; i < live.gameSelections.size(); ++i) {
            const auto &source = plan.settings.gameSelections[i];
            auto &item = live.gameSelections[i];
            if (item.tableFile != source.tableFile) item.ignoredNewerTable.clear();
            item.identity = source.identity;
            item.tableFile = source.tableFile;
            item.romRoot = source.romRoot;
            item.integrationOverrideFile = source.integrationOverrideFile;
            item.detectedFile = source.detectedFile;
        }
        const auto &rows = plan.settings.gameSelections;
        live.gameSelections.insert(live.gameSelections.end(), rows.begin()+live.gameSelections.size(), rows.end());
        return true;
    }
};

} // namespace kiki::native::workbench
