#include "KikiGadgetOperations.h"
#include "UiStrings.h"
#include "modules/launchpad/table_companions/TableCompanions.h"
#include "modules/launchpad/backglass/BackglassInstall.h"
#include "modules/launchpad/backglass/MediaCatalog.h"

#include <algorithm>
#include <filesystem>

namespace kiki::gadget_app {
namespace {
namespace companions = kiki::native::table_companions;
namespace files = kiki::native::companion_files;
using Mode = files::Mode;
using native::choice::fileAction;
using native::ui_style::setup::Mark;

void setFolder(std::vector<files::FolderPreference> &preferences,
               const std::wstring &table, Mode mode) {
    const auto folder = fs::path(table).parent_path();
    preferences.erase(std::remove_if(preferences.begin(), preferences.end(),
        [&](const auto &item) { return files::samePath(item.directory, folder); }), preferences.end());
    preferences.push_back({folder.wstring(), mode});
}

bool savePreference(AppState *state, const kiki::native::workbench::Settings &previous, HWND owner) {
    std::wstring error;
    if (kiki::native::workbench::saveSettings(state->paths, state->workbench, &error)) return true;
    state->workbench = previous;
    state->log.write(L"[table-companions] preference save failed: " + error);
    kiki::native::notice::show(owner, error.c_str(),
        L"The choice could not be remembered", MB_OK | MB_ICONWARNING);
    return false;
}
}  // namespace

files::Mode tableCompanionMode(AppState *state, const std::wstring &table) {
    return files::preferredMode(state->workbench.companionFileMode,
        state->workbench.companionFolderPreferences, table);
}

CompanionChoice chooseTableCompanionMode(AppState *state, const std::wstring &table,
                                         const std::vector<std::wstring> &sharedPaths, HWND owner,
                                         const std::wstring &previous) {
    if (!owner) owner = state->window;
    const auto current = tableCompanionMode(state, table);
    if (current != Mode::Ask) return {current, false, false};
    const auto folder = fs::path(table).parent_path();
    // Keep the default local to this file. A second version can still prompt for sharing.
    const auto &preferences = state->workbench.companionFolderPreferences;
    const bool explicitAsk = std::any_of(preferences.begin(), preferences.end(),
        [&](const auto &item) { return files::samePath(item.directory, folder); });
    const auto *entry = selectedSimpleTable(state);
    if (!explicitAsk && entry && !files::anotherTableInFolder(table, entry->tableFiles, previous))
        return {Mode::PerTable, false, false};
    std::wstring paths = L"Folder    " + folder.wstring();
    if (sharedPaths.empty()) paths += L"\r\nNo files to share yet.";
    else {
        paths += L"\r\n\r\nShared files";
        for (const auto &path : sharedPaths) {
            const fs::path file(path);
            paths += L"\r\n    " + (files::samePath(file.parent_path(), folder) ? file.filename().wstring() : path);
        }
    }
    paths += L"\r\n\r\n";
    paths += ui_text::companionExplanation;
    kiki::native::choice::Verification remember{ui_text::rememberCompanions, false};
    const int picked = native::choice::showFileChoices(owner, L"Table files",
        ui_text::companionQuestion, L"Gadget remembers your choice for this folder.", paths,
        {fileAction(1, Mark::Folder, ui_text::shareCompanions, ui_text::shareCompanionsDetail),
         fileAction(2, Mark::Archive, ui_text::separateCompanions, ui_text::separateCompanionsDetail),
         fileAction(3, Mark::Later, previous.empty() ? L"Cancel launch" : L"Not now",
                    L"Leave files and preferences unchanged.")},
        1, dialogTheme(state), &remember);
    if (picked != 1 && picked != 2) return {};
    return {picked == 1 ? Mode::Shared : Mode::PerTable, remember.checked, true};
}

void rememberTableCompanionChoice(AppState *state, const std::wstring &table, const CompanionChoice &choice, HWND owner) {
    if (!owner) owner = state->window;
    if (!choice.asked || choice.mode == Mode::Leave) return;
    const auto previous = state->workbench;
    if (choice.remember) {
        state->workbench.companionFileMode = files::storedMode(choice.mode);
        auto &folders = state->workbench.companionFolderPreferences;
        folders.erase(std::remove_if(folders.begin(), folders.end(), [&](const auto &item) {
            return files::samePath(item.directory, fs::path(table).parent_path());
        }), folders.end());
    }
    else setFolder(state->workbench.companionFolderPreferences, table, choice.mode);
    savePreference(state, previous, owner);
}

void changeTableCompanionPreference(AppState *state, HWND owner) {
    if (!state) return;
    if (!owner) owner = state->window;
    const auto *selected = selectedSimpleTable(state);
    const auto table = selected ? selectedTableFile(state, *selected) : std::wstring();
    std::vector<kiki::native::choice::Item> scopes{{1, L"Default for all table folders", L"Folders with their own preference keep it."}};
    if (!table.empty()) scopes.push_back({2, L"This table folder", fs::path(table).parent_path().wstring()});
    scopes.push_back({3, L"Individual files overriding shared settings",
        L"Change the remembered choice for all tables, or ask again."});
    const int scope = kiki::native::choice::show(owner, L"Table files", L"Choose which preference to change",
        L"Choose how future table files are prepared and whether Gadget asks first.", scopes, 1, dialogTheme(state));
    if (!scope) return;
    if (scope == 3) {
        const auto policy = companions::parseOverridePolicy(state->workbench.companionOverridePolicy);
        const int picked = kiki::native::choice::show(owner, L"Table files",
            L"When individual files override shared settings",
            L"This preference is saved for all tables and survives restarting Gadget.",
            {{1, L"Ask me", L"Review the files before choosing. Clears earlier acknowledgements."},
             {2, L"Always use shared files", L"Back up individual overrides so the shared files take effect."},
             {3, L"Always keep individual files", L"Keep each table's overrides without prompting."}},
            policy == companions::OverridePolicy::UseShared ? 2 : policy == companions::OverridePolicy::KeepIndividual ? 3 : 1,
            dialogTheme(state));
        if (!picked) return;
        const auto previous = state->workbench;
        state->workbench.companionOverridePolicy = picked == 2 ? L"shared" : picked == 3 ? L"individual" : L"ask";
        state->workbench.acknowledgedCompanionOverrides.clear();
        savePreference(state, previous, owner);
        return;
    }
    const int picked = native::choice::showFileChoices(owner, L"Table files", ui_text::companionQuestion,
        scope == 2 ? L"This preference applies only to this folder." : L"Folders with their own preferences keep them.",
        scope == 2 ? L"Folder    " + fs::path(table).parent_path().wstring() + L"\r\n" + ui_text::companionExplanation
                   : std::wstring(ui_text::companionExplanation),
        {fileAction(1, Mark::Later, scope == 2 ? L"Ask next time" : L"Ask for each folder",
                    L"Choose how to handle files when you change tables."),
         fileAction(2, Mark::Folder, ui_text::shareCompanions, ui_text::shareCompanionsDetail),
         fileAction(3, Mark::Archive, ui_text::separateCompanions, ui_text::separateCompanionsDetail),
         fileAction(4, Mark::Settings, scope == 2 ? L"Use the default" : ui_text::leaveCompanions,
                    scope == 2 ? L"Remove this folder's preference." : L"Skip file sharing and copying.")}, 1, dialogTheme(state));
    if (!picked) return;
    const auto mode = picked == 2 ? Mode::Shared : picked == 3 ? Mode::PerTable : picked == 4 ? Mode::Leave : Mode::Ask;
    const auto previous = state->workbench;
    if (scope == 1) state->workbench.companionFileMode = files::storedMode(mode);
    else if (picked == 4) {
        auto &folders = state->workbench.companionFolderPreferences;
        folders.erase(std::remove_if(folders.begin(), folders.end(), [&](const auto &item) {
            return files::samePath(item.directory, fs::path(table).parent_path());
        }), folders.end());
    }
    else setFolder(state->workbench.companionFolderPreferences, table, mode);
    if (savePreference(state, previous, owner) && scope == 2 && picked == 2)
        prepareCompanionsAfterTableChange(state, table, table, owner);
}

bool confirmSharedSettingsBeforeLaunch(AppState *state, const std::wstring &table) {
    if (files::layoutFormat(state->workbench.vpxExecutable) == files::LayoutFormat::Nixie &&
        ((files::existing(table, files::Kind::Nixie).empty() && !files::existing(table, files::Kind::ScoreView).empty()) ||
         files::needsNixieSettings(files::existing(table, files::Kind::Ini)) || files::needsNixieSettings(vpxSettingsIniPath(state)))) {
        if (!prepareCompanionsAfterTableChange(state, table, table, state->window)) return false;
        // A declined migration must not silently launch with the wrong display source.
        if ((files::existing(table, files::Kind::Nixie).empty() && !files::existing(table, files::Kind::ScoreView).empty()) ||
            files::needsNixieSettings(files::existing(table, files::Kind::Ini)) || files::needsNixieSettings(vpxSettingsIniPath(state))) return false;
    }
    if (!files::folderNamesPreferred(table, tableCompanionMode(state, table))) return true;
    const auto policy = companions::parseOverridePolicy(state->workbench.companionOverridePolicy);
    if (policy == companions::OverridePolicy::KeepIndividual) return true;
    const auto key = companions::sharedIniOverrideKey(table);
    const auto &acknowledged = state->workbench.acknowledgedCompanionOverrides;
    if (key.empty() || (policy == companions::OverridePolicy::Ask &&
        std::find(acknowledged.begin(), acknowledged.end(), key) != acknowledged.end())) return true;
    return prepareCompanionsAfterTableChange(state, table, table, state->window, true);
}

bool prepareCompanionsAfterTableChange(AppState *state, const std::wstring &previousTable,
                                       const std::wstring &newTable, HWND owner, bool beforeLaunch) {
    if (!state || newTable.empty()) return false;
    if (!owner) owner = state->window;
    if (state->managedVpxProcess || state->remoteSession.running()) {
        kiki::native::notice::show(owner, L"Close the running VPX table before preparing companion files.",
            L"Table settings are in use", MB_OK | MB_ICONINFORMATION);
        return false;
    }
    namespace media = kiki::native::backglass::media_installation;
    std::wstring migrationError;
    if (!media::migrateLegacySources(previousTable, &migrationError) ||
        !media::migrateLegacySources(newTable, &migrationError)) {
        kiki::native::notice::show(owner, migrationError.c_str(), L"Could not prepare media records", MB_OK | MB_ICONWARNING);
        return false;
    }
    const auto candidate = companions::plan(previousTable, newTable, Mode::Shared, files::layoutFormat(state->workbench.vpxExecutable), vpxSettingsIniPath(state));
    // If nothing exists to share, INI creation presents the same choice later.
    if (candidate.actions.empty() && candidate.overrides.empty() && candidate.errors.empty())
        return prepareNodeLcdTable(state, newTable);
    const auto choice = beforeLaunch ? CompanionChoice{Mode::Shared, false, false}
        : chooseTableCompanionMode(state, newTable, candidate.carriedFiles, owner,
                                   previousTable.empty() ? newTable : previousTable);
    const auto mode = choice.mode;
    if (mode == Mode::Leave) return !beforeLaunch;
    const auto plan = companions::plan(previousTable, newTable, mode, files::layoutFormat(state->workbench.vpxExecutable), vpxSettingsIniPath(state));
    const auto policy = companions::parseOverridePolicy(state->workbench.companionOverridePolicy);
    bool useShared = mode == Mode::Shared && policy == companions::OverridePolicy::UseShared;
    kiki::native::choice::Verification rememberOverrides{
        L"Remember my choice for all tables", false};
    if (companions::needsReview(plan, policy)) {
        std::vector<kiki::native::choice::Item> choices{{1,
            mode == Mode::Shared ? L"Use shared files" : L"Prepare table files",
            plan.overrides.empty() ? L"Apply the changes listed above."
                : L"Back up this table’s files and use the folder’s settings."}};
        if (!plan.overrides.empty()) choices.push_back(fileAction(2, Mark::Save, L"Keep individual files",
            L"Keep using this table’s settings. Other versions can use shared files."));
        const int picked = kiki::native::choice::showFileChoices(owner, L"Table files",
            beforeLaunch ? ui_text::sharedIniOverrideTitle : L"Review table files",
            beforeLaunch ? ui_text::sharedIniOverrideExplanation :
                plan.overrides.empty() ? L"Check the changes before applying them." :
                plan.actions.empty() ? L"Choose which files this table will use." :
                L"Both choices prepare the files below for future versions.",
            companions::review(plan),
            choices, policy == companions::OverridePolicy::KeepIndividual && !plan.overrides.empty() ? 2 : 1,
            dialogTheme(state), !plan.overrides.empty() && mode == Mode::Shared ? &rememberOverrides : nullptr);
        if (!picked) return false;
        useShared = mode == Mode::Shared && picked == 1;
    }
    const auto result = companions::apply(plan, true, useShared);
    for (const auto &path : result.copied) state->log.write(L"[table-companions] prepared " + path);
    for (const auto &path : result.created) state->log.write(L"[table-companions] created " + path);
    for (const auto &path : result.backups) state->log.write(L"[table-companions] backed up override " + path);
    std::wstring errors;
    for (const auto &action : plan.actions) {
        if (_wcsicmp(fs::path(action.destination).extension().c_str(), L".directb2s") != 0 ||
            std::find(result.copied.begin(), result.copied.end(), action.destination) == result.copied.end()) continue;
        std::wstring error;
        if (!media::catalog().copyIdentity(action.source, action.destination, &error)) errors += error + L"\r\n";
    }
    for (const auto &error : result.errors) { state->log.write(L"[table-companions] " + error); errors += error + L"\r\n"; }
    if (kiki::native::backglass::backglassInstalled(newTable) && (!result.copied.empty() || !result.backups.empty())) {
        std::wstring error;
        if (!kiki::native::backglass::enableB2sPlugin(newTable, &error, mode == Mode::Shared)) errors += error;
    }
    if (!errors.empty()) kiki::native::notice::show(owner, errors.c_str(),
        L"Some table files were not prepared", MB_OK | MB_ICONWARNING);
    else if (!result.copied.empty() || !result.created.empty() || !result.backups.empty())
        appendStatus(state, mode == Mode::Shared ? L"Shared table folder files are ready." : L"Table files are ready.");
    if (errors.empty()) {
        rememberTableCompanionChoice(state, newTable, choice, owner);
        const auto previous = state->workbench;
        if (rememberOverrides.checked) {
            state->workbench.companionOverridePolicy = useShared ? L"shared" : L"individual";
            state->workbench.acknowledgedCompanionOverrides.clear();
        }
        // A table-specific acknowledgement also survives restarts. The global
        // policy additionally covers new tables and changed INI contents.
        if (mode == Mode::Shared && !useShared) {
            const auto key = companions::sharedIniOverrideKey(newTable);
            auto &acknowledged = state->workbench.acknowledgedCompanionOverrides;
            if (!key.empty() && std::find(acknowledged.begin(), acknowledged.end(), key) == acknowledged.end())
                acknowledged.push_back(key);
        }
        if (state->workbench.companionOverridePolicy != previous.companionOverridePolicy ||
            state->workbench.acknowledgedCompanionOverrides != previous.acknowledgedCompanionOverrides)
            savePreference(state, previous, owner);
    }
    refreshSelectedTableReadiness(state);
    refreshSelectedBackglassState(state);
    return errors.empty() && prepareNodeLcdTable(state, newTable);
}
}  // namespace kiki::gadget_app
