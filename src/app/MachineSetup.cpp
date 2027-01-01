#include "KikiGadgetOperations.h"
#include "TableStorageSidecars.h"
#include "modules/vpx/companion_files/TableSetupReview.h"
#include "modules/vpx/companion_files/CompanionFiles.h"
#include <tlhelp32.h>
#include "modules/vpx/companion_files/MachineTableDefaults.h"

namespace kiki::gadget_app {
namespace {
namespace defaults = native::machine_defaults;
namespace setup = native::table_setup_review;
namespace files = native::companion_files;
using Mark = native::ui_style::setup::Mark;
using native::choice::fileAction;

bool settingsIdle(AppState *app){
    if(app->runtime->running()||app->managedVpxProcess||app->remoteSession.running()||app->vpxSetupRunning.load())return false;
    HANDLE snap=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);if(snap==INVALID_HANDLE_VALUE)return false;
    PROCESSENTRY32W p{};p.dwSize=sizeof(p);bool ok=Process32FirstW(snap,&p)!=FALSE;
    if(ok)do{if(_wcsnicmp(p.szExeFile,L"VPinball",8)==0)ok=false;}while(Process32NextW(snap,&p));
    CloseHandle(snap);return ok;
}
bool createTableIni(const std::wstring &path, const std::string &contents, std::wstring *error) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        const bool ok = WriteFile(file, contents.data(), static_cast<DWORD>(contents.size()), &written, nullptr)
            && written == contents.size() && FlushFileBuffers(file);
        CloseHandle(file);
        if (ok) return true;
        DeleteFileW(path.c_str());
    }
    *error = L"Could not create the new INI. It may have appeared since review. Review the changes again.";
    return false;
}

enum Action { Inherit = 1, Template, OneTable, Ask };

bool saveChoice(AppState *state, bool automatic, std::wstring *error, bool ask = false) {
    const auto before = state->workbench;
    state->workbench.machineSetupStatus = ask ? L"ask" : L"complete";
    state->workbench.automaticTableDefaults = automatic;
    if (native::workbench::saveSettings(state->paths, state->workbench, error)) return true;
    state->workbench = before;
    native::workbench::saveSettings(state->paths, before, nullptr);
    return false;
}

bool saveLayout(AppState *state, const std::string &before, const std::string &after,
                bool automatic, std::wstring &error) {
    if (!defaults::saveProfile(state->paths.dataRoot, before, after, &error)) return false;
    if (saveChoice(state, automatic, &error)) return true;
    std::wstring rollback;
    if (!defaults::saveProfile(state->paths.dataRoot, after, before, &rollback)) error += L"\n" + rollback;
    return false;
}

void importSettings(AppState *state, HWND owner, bool oneTable, std::wstring &error,
                    const std::wstring &installed = {}, bool kikiTable = false, bool remember = false) {
    const auto directory = state->setupSelections.selectedTablesDirectory;
    const auto source = choosePath(owner, false, L"Choose a working INI from any VPX folder",
        {directory, L"VPX settings", L"*.ini"});
    if (source.empty()) return;
    const auto globalPath = vpxSettingsIniPath(state);
    std::string bytes, global;
    if (!defaults::read(source,&bytes,&error,false) || !defaults::read(globalPath,&global,&error)) return;
    const auto portable = defaults::captureViewSettings(bytes);
    if (portable.empty()) {
        error = L"Choose a table INI with camera or display settings. Game settings and paths cannot be copied.";
        return;
    }
    std::wstring report = L"From    " + source + L"\r\n";
    if (!oneTable) {
        std::string before, after;
        setup::Review review;
        if (!defaults::read(defaults::profilePath(state->paths.dataRoot), &before, &error) ||
            !setup::build(portable, global, true, &review, &error) ||
            !setup::compose(before, review, &after, &error)) return;
        report += L"\r\n";
        for (const auto &group : review.choices)
            report += native::wide(group.title + "    " + group.sourceValue) + L"\r\n";
        if (review.choices.empty() && defaults::captureViewSettings(before).empty()) {
            if (!saveChoice(state,false,&error)) return;
            native::notice::show(owner,L"These settings already match VPX. No layout changes are needed.",
                                 L"Table Setup", MB_OK | MB_ICONINFORMATION);
            return;
        }
        if (review.choices.empty()) report += L"All display values match VPX. Saving will remove your saved view overrides.\r\n";
        report += L"\r\nThese replace your saved view preferences. Matching settings will follow VPX. "
                  L"Existing table INIs and VPX settings stay unchanged.";
        if (native::choice::showConfirmation(owner, L"Table Setup", L"Reuse this layout for new tables?",
            report, {fileAction(1,Mark::Save,L"Save for new tables",L"Use this layout when Gadget creates a missing table INI.")},
            L"Keep my current settings", dialogTheme(state)) != 1) return;
        std::string current;
        if (globalPath != vpxSettingsIniPath(state) || !defaults::read(globalPath,&current,&error) || current != global) {
            error = L"VPX settings changed. Review the INI again.";
            return;
        }
        if (!saveLayout(state, before, after, !review.choices.empty(), error)) return;
        appendStatus(state,L"Layout saved. Existing table INIs are unchanged.");
        return;
    }

    const auto table = !installed.empty() ? installed : choosePath(owner,false,L"Choose the VPX table to receive the layout",
        {directory,L"Visual Pinball tables",L"*.vpx"});
    if (table.empty()) return;
    const auto existing = native::managed_vpx::existingTableSidecar(table);
    const auto target = existing.empty() ? std::filesystem::path(table).replace_extension(L".ini").wstring() : existing;
    const auto sameFile = [&](const std::wstring &path) {
        std::error_code ec;
        return files::samePath(target,path) || std::filesystem::equivalent(target,path,ec);
    };
    if (sameFile(source) || sameFile(globalPath) ||
        _wcsicmp(std::filesystem::path(table).extension().c_str(),L".vpx") != 0) {
        error = L"Choose a different VPX table. The source and VPX global INI must stay unchanged.";
        return;
    }
    std::string before;
    std::vector<defaults::Entry> entries;
    if (!defaults::parse(portable,&entries,&error) || !defaults::validatePreferences(entries,&error) ||
        (!existing.empty() && !defaults::read(target,&before,&error,false))) return;
    // A new Kiki INI must also contain the normal plugin and storage settings.
    // Otherwise VPX would find a display-only file and skip first-launch setup.
    if (kikiTable && existing.empty()) {
        if (!defaults::starter(state->paths.dataRoot, globalPath, state->workbench.machineType,
                               false, &before, &error, files::layoutFormat(state->workbench.vpxExecutable))) return;
        applyStorageToStarter(fs::path(table).parent_path(), &before);
    }
    std::string priorProfile, nextProfile;
    setup::Review review;
    if (remember && (!defaults::read(defaults::profilePath(state->paths.dataRoot), &priorProfile, &error) ||
                     !setup::build(portable, global, true, &review, &error) ||
                     !setup::compose(priorProfile, review, &nextProfile, &error))) return;
    const auto plan = defaults::preview(before,global,entries);
    std::vector<defaults::Entry> checked;
    if (!defaults::parse(plan.after,&checked,&error)) return;
    if (plan.before == plan.after && !remember) {
        native::notice::show(owner,L"This table already uses that layout.",L"Table Setup",MB_OK | MB_ICONINFORMATION);
        return;
    }
    report += L"To        " + target + L"\r\n\r\n";
    if (!existing.empty()) report += L"Gadget will back up this INI first. All table versions sharing this file will use the changes.\r\n\r\n";
    if (remember) report += L"Also use this layout for future tables without settings.\r\n\r\n";
    for (const auto &change : plan.changes) report += native::wide(change) + L"\r\n";
    if (native::choice::showConfirmation(owner,L"Table Setup",L"Copy this layout?",
        report, {fileAction(1,Mark::Save,L"Copy settings",L"Only the listed camera and display settings will change.")},
        L"Leave the table unchanged",dialogTheme(state)) != 1) return;
    if (!settingsIdle(state)) { error = L"Close VPX and any running games before copying settings."; return; }
    std::string current;
    if (!native::regularFile(table) || sameFile(source) || sameFile(globalPath) || globalPath != vpxSettingsIniPath(state) ||
        !defaults::read(globalPath,&current,&error) || current != global ||
        native::managed_vpx::existingTableSidecar(table) != existing) {
        error = L"The table or VPX settings changed. Review the layout again.";
        return;
    }
    std::wstring backup;
    if (plan.before != plan.after) {
        if (existing.empty() ? !createTableIni(target,plan.after,&error)
                             : !defaults::apply(target,globalPath,plan,&backup,&error)) return;
        appendStatus(state, backup.empty() ? L"Created " + target : L"Layout copied. Backup: " + backup);
    }
    if (remember && !saveLayout(state, priorProfile, nextProfile, !review.choices.empty(), error))
        error = L"Could not remember this layout for future tables.\r\n" + error;
}

void reportError(HWND owner, const std::wstring &error) {
    if (!error.empty()) native::notice::show(owner,error.c_str(),L"Table Setup",MB_OK | MB_ICONWARNING);
}
} // namespace

void showMachineSetup(AppState *state, HWND owner) {
    if (!state->setupReady() || state->guidedSetupActive) return;
    if (!owner) owner = state->window;
    const auto &prefs = state->workbench;
    const auto current = setup::askForLayout(prefs.machineSetupStatus, prefs.automaticTableDefaults)
        ? L"Gadget asks when you install a new table."
        : prefs.automaticTableDefaults && prefs.machineSetupStatus == L"complete"
            ? L"New tables use your saved layout." : L"New tables follow VPX.";
    const int action = native::choice::showFileChoices(owner,L"Table Setup",L"Table Setup",
        L"Camera and display settings", current,
        {fileAction(Ask,Mark::Monitor,L"Ask for each new table",L"Choose a layout when you install a table."),
         fileAction(Inherit,Mark::Monitor,L"Use my VPX settings",L"Use VPX defaults for new tables without asking."),
         fileAction(Template,Mark::Folder,L"Reuse a working INI",L"Save a layout for future tables."),
         fileAction(OneTable,Mark::Save,L"Copy a layout to one table",L"Choose a settings file and a table, then review the changes.")},
        0, dialogTheme(state));
    std::wstring error;
    if (action == Inherit || action == Ask) {
        if (saveChoice(state,false,&error,action == Ask))
            appendStatus(state, action == Ask ? L"Gadget will ask for each new table." : L"New tables will follow VPX settings.");
    } else if (action == Template || action == OneTable) {
        importSettings(state,owner,action == OneTable,error);
    }
    reportError(owner,error);
}

void offerInstalledTableLayout(AppState *state, const std::wstring &table, bool kikiTable) {
    if (!native::regularFile(table)) return;
    const bool configured = !native::managed_vpx::existingTableSidecar(table).empty();
    const auto &prefs = state->workbench;
    std::wstring error;
    if (!setup::askForLayout(prefs.machineSetupStatus, prefs.automaticTableDefaults)) {
        // Kiki's normal sidecar creation applies the saved profile at first launch.
        if (configured || kikiTable || !prefs.automaticTableDefaults || prefs.machineSetupStatus != L"complete") return;
        std::string profile;
        if (defaults::read(defaults::profilePath(state->paths.dataRoot), &profile, &error)) {
            const auto view = defaults::captureViewSettings(profile);
            if (!view.empty() && settingsIdle(state) && native::managed_vpx::existingTableSidecar(table).empty())
                createTableIni(fs::path(table).replace_extension(L".ini").wstring(), view, &error);
        }
        reportError(state->window, error);
        return;
    }
    native::choice::Verification remember{L"Remember my choice for future tables", false};
    const int action = native::choice::showFileChoices(state->window, L"Table Setup",
        L"How should this table look?", fs::path(table).filename().wstring(),
        configured ? L"This table already has settings. Keep them or review changes before copying a layout."
                   : L"Choose the camera and display settings for this table. You can change them later in Table Setup.",
        {fileAction(Inherit, Mark::Monitor, L"Use my current VPX settings", L"Recommended. Keep your usual camera and display settings."),
         fileAction(Template, Mark::Folder, L"Copy settings from another table", L"Choose another table's settings file (.ini).")},
        Inherit, dialogTheme(state), &remember);
    if (action == Inherit && remember.checked) saveChoice(state, false, &error);
    if (action == Template) importSettings(state, state->window, true, error, table, kikiTable, remember.checked);
    reportError(state->window, error);
}
}
