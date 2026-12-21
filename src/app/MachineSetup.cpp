#include "KikiGadgetOperations.h"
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

enum Action { Inherit = 1, Template, OneTable };

bool saveChoice(AppState *state, bool automatic, std::wstring *error) {
    const auto before = state->workbench;
    state->workbench.machineSetupStatus = L"complete";
    state->workbench.automaticTableDefaults = automatic;
    if (native::workbench::saveSettings(state->paths, state->workbench, error)) return true;
    state->workbench = before;
    native::workbench::saveSettings(state->paths, before, nullptr);
    return false;
}

void importSettings(AppState *state, HWND owner, bool oneTable, bool firstTime, std::wstring &error) {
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
            if (firstTime && !saveChoice(state,false,&error)) return;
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
        if (!defaults::saveProfile(state->paths.dataRoot,before,after,&error)) return;
        if (!saveChoice(state,!review.choices.empty(),&error)) {
            std::wstring rollback;
            if (!defaults::saveProfile(state->paths.dataRoot,after,before,&rollback)) error += L"\n" + rollback;
            return;
        }
        appendStatus(state,L"Layout saved. Existing table INIs are unchanged.");
        return;
    }

    const auto table = choosePath(owner,false,L"Choose the VPX table to receive the layout",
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
    const auto plan = defaults::preview(before,global,entries);
    std::vector<defaults::Entry> checked;
    if (!defaults::parse(plan.after,&checked,&error)) return;
    if (plan.before == plan.after) {
        native::notice::show(owner,L"This table already uses that layout.",L"Table Setup",MB_OK | MB_ICONINFORMATION);
        return;
    }
    report += L"To        " + target + L"\r\n\r\n";
    if (!existing.empty()) report += L"Gadget will back up this INI first. All table versions sharing this file will use the changes.\r\n\r\n";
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
    if (existing.empty() ? !createTableIni(target,plan.after,&error)
                         : !defaults::apply(target,globalPath,plan,&backup,&error)) return;
    appendStatus(state, backup.empty() ? L"Created " + target : L"Layout copied. Backup: " + backup);
}

void openSetup(AppState *state, HWND owner, bool firstTime) {
    std::vector<native::choice::Item> choices{
        fileAction(Inherit,Mark::Monitor,firstTime ? L"No thanks, use my VPX settings" : L"Use my VPX settings",
                   firstTime ? L"Keep my setup and don't ask again." : L"Stop applying saved layouts to new table INIs."),
        fileAction(Template,Mark::Folder,L"Reuse a working INI",L"Start new tables with a layout from another VPX folder.")};
    if (!firstTime)
        choices.push_back(fileAction(OneTable,Mark::Save,L"Copy a layout to one table",L"Choose a source INI and a destination table, then review the changes."));
    const int action = native::choice::showFileChoices(owner,L"Table Setup",L"Table Setup",
        L"Camera and display settings", firstTime ?
        L"Already happy with Visual Pinball? Keep your settings. If you're trying Kiki in a new folder, you can bring over a layout that works." :
        state->workbench.automaticTableDefaults && state->workbench.machineSetupStatus == L"complete" ?
        L"Gadget uses your saved preferences when creating a missing table INI. Existing files stay as they are unless you choose to copy a layout." :
        L"New tables follow VPX. You can reuse a layout without copying game settings, ROM paths or saves.",
        choices, firstTime ? Inherit : 0, dialogTheme(state));
    std::wstring error;
    if (action == Inherit) {
        if (saveChoice(state,false,&error)) appendStatus(state,L"New tables will follow VPX settings.");
    } else if (action == Template || action == OneTable) {
        importSettings(state,owner,action == OneTable,firstTime,error);
    }
    if (!error.empty()) native::notice::show(owner,error.c_str(),L"Table Setup",MB_OK | MB_ICONWARNING);
}
} // namespace

void showMachineSetup(AppState *state, HWND owner) {
    if (state->setupReady() && !state->guidedSetupActive)
        openSetup(state,owner ? owner : state->window,false);
}

void offerMachineSetup(AppState *state) {
    if(state->machineSetupOffered || state->startupLoading ||
       !setup::needsOffer(state->setupReady(), state->guidedSetupActive,
                          state->workbench.machineSetupStatus, state->workbench.machineType) ||
       state->startupAutoStart || !state->startupReplayLog.empty() || state->managedVpxProcess ||
       state->runtime->running() || state->remoteSession.running() || state->vpxSetupRunning.load() ||
       !IsWindowVisible(state->window) || IsIconic(state->window) || !IsWindowEnabled(state->window) ||
       GetForegroundWindow()!=state->window) return;
    state->machineSetupOffered=true; // Nested modal timers cannot offer it again.
    openSetup(state,state->window,true);
}
}
