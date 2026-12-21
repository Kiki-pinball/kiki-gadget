#include "UiStrings.h"
#include "OptionsWindowDetail.h"
#include "modules/workspace/shell/DialogChrome.h"
#include "modules/diagnostics/logs/LogLocations.h"
#include "modules/runtime/launch/RomLaunch.h"
#include "modules/vpx/setup/TopperWindowSetup.h"
#include "platform/windows/DisplayScalingMath.h"
#include "platform/windows/ConfiguredDisplayAction.h"
#include <fstream>
#include <iterator>

namespace kiki::gadget_app::options {
namespace native = kiki::native;
using Form = native::options_form::Form;
using native::options_form::notification;

void section(Form &f, const wchar_t *title, int &y) {
    if (y) y += native::ui_style::space::large;
    f.add(L"STATIC", title, SS_OWNERDRAW | SS_NOPREFIX, kSection, 0, y, 0, 28, 18);
    y += 36;
}

namespace {
void createForm(Context *c, Form &form) {
    const auto &theme = c->chromeTheme;
    form.colors = {theme.background, theme.panel, theme.muted, theme.accent};
    form.create(c->window, nullptr,
                [c](HWND parent, const wchar_t *kind, const wchar_t *text, DWORD style, int id) {
                    return createControl(c, parent, kind, text, style, id);
                });
}
struct ChoiceField {
    int id;
    const wchar_t *label;
    std::wstring native::workbench::Settings::*member;
    std::vector<std::pair<const wchar_t *, const wchar_t *>> choices;
};
const std::vector<ChoiceField> choices{
    {Minimize,
     L"When minimizing Kiki",
     &native::workbench::Settings::minimizePreference,
     {{L"Ask", L""}, {L"System tray", L"tray"}, {L"Taskbar", L"taskbar"}}},
    {NewerTables,
     L"When a newer VPX table is found in a game folder",
     &native::workbench::Settings::newerTablePreference,
     {{L"Prompt before switching (created or modified date)", L""},
      {L"Automatically switch to the newest table", L"always"},
      {L"Never switch automatically or prompt", L"never"}}},
    {TableFilenames,
     L"Match selected / downloaded VPX filenames to their game folder",
     &native::workbench::Settings::tableFilenamePreference,
     {{L"Keep original filenames (default)", L"never"},
      {L"Ask before renaming; offer a remembered choice", L"ask"},
      {L"Automatically rename with dated backups", L"always"}}}};
struct ToggleField {
    int id;
    const wchar_t *label;
    bool native::workbench::Settings::*member;
};
const std::vector<ToggleField> toggles{
    {ProtectEditorSaves, L"Protect ROM saves during editor testing (discard test-session saves)",
     &native::workbench::Settings::protectEditorRomSaves},
    {CloseToTray, L"Close button minimizes to the system tray",
     &native::workbench::Settings::closeToTray},
    {RememberPlacement, L"Remember ROM screen size and position",
     &native::workbench::Settings::rememberRomPlacement},
    {ToolkitTopmost, L"Keep Toolkit windows on top by default",
     &native::workbench::Settings::toolkitAlwaysOnTop},
    {ShowFps, L"Show the ROM display FPS overlay", &native::workbench::Settings::showFps},
    {Insider, L"Enable Insider Connected by default",
     &native::workbench::Settings::insiderConnectedEnabled},
    {Topper, L"Enable topper support by default", &native::workbench::Settings::topperEnabled}};
void label(Form &f, const std::wstring &text, int y, int height = 24) {
    f.add(L"STATIC", text, SS_LEFT | SS_NOPREFIX, height > 24 ? kDescription : -1, 0, y, 0, height, 18);
}
void button(Form &f, const wchar_t *text, int id, int x, int y, int width = 92) {
    f.add(L"BUTTON", text, WS_TABSTOP | BS_OWNERDRAW, id, x, y, width, native::ui_style::surface_style::tool::actionHeight);
}
HWND combo(Form &f, int id, int y, int right = 18) {
    return f.add(L"COMBOBOX", L"", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, id, 0, y, 0, 240,
                 right);
}
void addChoice(Context *c, Form &f, int id, int &y) {
    for (const auto &field : choices)
        if (field.id == id) {
            label(f, field.label, y);
            HWND control = combo(f, id, y + 25);
            int selected = 0;
            for (size_t i = 0; i < field.choices.size(); ++i) {
                SendMessageW(control, CB_ADDSTRING, 0,
                             reinterpret_cast<LPARAM>(field.choices[i].first));
                if (c->state->workbench.*field.member == field.choices[i].second)
                    selected = static_cast<int>(i);
            }
            SendMessageW(control, CB_SETCURSEL, selected, 0);
            y += 76;
        }
}
void check(Form &f, int id, const wchar_t *text, bool value, int &y, int indent = 0) {
    HWND control = f.add(L"BUTTON", text, WS_TABSTOP | BS_AUTOCHECKBOX, id, indent, y, 0, 32, 18);
    SendMessageW(control, BM_SETCHECK, value ? BST_CHECKED : BST_UNCHECKED, 0);
    y += 40;
}
void addToggle(Context *c, Form &f, int id, int &y) {
    for (const auto &field : toggles)
        if (field.id == id)
            check(f, id, field.label, c->state->workbench.*field.member, y);
}
void path(Form &f, const wchar_t *title, int id, const std::wstring &value, int browse, int save,
          int &y) {
    label(f, title, y);
    f.add(L"EDIT", value, WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, id, 0, y + 25, 0, 36, 222);
    button(f, L"Browse...", browse, -208, y + 25);
    button(f, L"Save", save, -110, y + 25);
    y += 76;
}
HWND control(Context *c, int id) {
    const auto &form = c->forms[c->category];
    return form ? GetDlgItem(form->window, id) : nullptr;
}
std::wstring text(Context *c, int id) { return controlText(c->forms[c->category]->window, id); }
bool checked(Context *c, int id) {
    return SendMessageW(control(c, id), BM_GETCHECK, 0, 0) == BST_CHECKED;
}
void set(Context *c, int id, const std::wstring &value) {
    SetWindowTextW(control(c, id), value.c_str());
}
bool busy(Context *c) {
    const auto *s = c->state;
    return s->runtime->running() || s->remoteSession.running() || s->managedVpxProcess ||
           s->vpxSetupRunning.load();
}
std::wstring vpxSettingsIni(Context *c) {
    return vpxSettingsIniPath(c->state);
}
bool requireIdle(Context *c) {
    if (!busy(c))
        return true;
    status(c, L"Stop the game and finish any support installation before changing installation "
              L"settings.");
    return false;
}
void monitorFields(Context *c) {
    HWND scale = control(c, Scale), rotation = control(c, Rotation);
    SendMessageW(scale, CB_RESETCONTENT, 0, 0);
    c->scales.clear();
    const int index = SendMessageW(control(c, Monitor), CB_GETCURSEL, 0, 0);
    if (index < 0 || index >= static_cast<int>(c->monitors.size()))
        return;
    const auto &m = c->monitors[index];
    int selected = -1;
    for (unsigned percent : native::display::kScalePercentSteps)
        if (m.scalable && percent >= m.minimumPercent && percent <= m.maximumPercent) {
            if (percent == m.scalePercent)
                selected = static_cast<int>(c->scales.size());
            c->scales.push_back(percent);
            auto name = std::to_wstring(percent) + L"%" +
                        (percent == m.recommendedPercent ? L" (recommended)" : L"");
            SendMessageW(scale, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name.c_str()));
        }
    SendMessageW(scale, CB_SETCURSEL, selected, 0);
    EnableWindow(scale, m.scalable);
    EnableWindow(control(c, ScaleApply), m.scalable);
    SendMessageW(rotation, CB_SETCURSEL, m.orientationDegrees / 90, 0);
}
void loadMonitors(Context *c) {
    std::wstring error, selectedName;
    HWND list = control(c, Monitor);
    const int old = SendMessageW(list, CB_GETCURSEL, 0, 0);
    if (old >= 0 && old < static_cast<int>(c->monitors.size()))
        selectedName = c->monitors[old].deviceName;
    SendMessageW(list, CB_RESETCONTENT, 0, 0);
    c->monitors.clear();
    if (!native::display::enumerateMonitors(&c->monitors, &error)) {
        status(c, error);
        return;
    }
    int selected = 0;
    for (size_t i = 0; i < c->monitors.size(); ++i) {
        const auto &m = c->monitors[i];
        if ((!selectedName.empty() && selectedName == m.deviceName) ||
            (selectedName.empty() && m.primary))
            selected = static_cast<int>(i);
        auto title = m.deviceName + L" — " + m.friendlyName + (m.primary ? L" (primary)" : L"");
        SendMessageW(list, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(title.c_str()));
    }
    SendMessageW(list, CB_SETCURSEL, selected, 0);
    monitorFields(c);

}
std::string readBytes(const std::wstring &path, bool *ok) {
    std::ifstream input(std::filesystem::path(path), std::ios::binary);
    if (!input) {
        *ok = false;
        return {};
    }
    std::string bytes{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    *ok = !input.bad();
    return bytes;
}
void loadIni(Context *c) {
    c->iniPath = vpxSettingsIni(c);
    bool ok = false;
    auto bytes = readBytes(c->iniPath, &ok);
    if (!ok) {
        EnableWindow(control(c, VpxIniSave), FALSE);
        status(c, L"VPX has not created its roaming settings file yet. Run VPX and save its "
                  L"settings first.");
        return;
    }
    EnableWindow(control(c, VpxIniSave), FALSE);
    if (bytes.size() > 2 * 1024 * 1024) {
        status(c, L"This settings file is too large for the inline editor (2 MB limit).");
        return;
    }
    c->iniUtf16 = bytes.size() >= 2 && static_cast<unsigned char>(bytes[0]) == 0xff &&
                  static_cast<unsigned char>(bytes[1]) == 0xfe;
    c->iniBom = bytes.compare(0, 3, "\xef\xbb\xbf") == 0;
    std::wstring value;
    if (c->iniUtf16) {
        if (bytes.size() % 2) {
            status(c, L"The settings file contains incomplete UTF-16 text.");
            return;
        }
        for (size_t i = 2; i < bytes.size(); i += 2)
            value.push_back(static_cast<unsigned char>(bytes[i]) |
                            (static_cast<unsigned char>(bytes[i + 1]) << 8));
    } else {
        const auto body = bytes.substr(c->iniBom ? 3 : 0);
        const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, body.data(),
                                              static_cast<int>(body.size()), nullptr, 0);
        if (!body.empty() && !count) {
            status(c, L"The settings file is not UTF-8 or UTF-16. Edit it with an editor that "
                      L"supports its encoding.");
            return;
        }
        value.resize(count);
        if (count)
            MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, body.data(),
                                static_cast<int>(body.size()), value.data(), count);
    }
    if (value.find(L'\0') != std::wstring::npos) {
        status(c, L"The settings file contains binary data and cannot be edited here.");
        return;
    }
    c->iniOriginal = bytes;
    set(c, VpxIniText, value);
    EnableWindow(control(c, VpxIniSave), TRUE);
}
void saveIni(Context *c) {
    if (!requireIdle(c))
        return;
    bool ok = false;
    const auto current = readBytes(c->iniPath, &ok);
    if (!ok || current != c->iniOriginal) {
        status(
            c,
            L"VPX settings changed on disk. Reload before editing so those changes are preserved.");
        return;
    }
    const auto value = text(c, VpxIniText);
    std::string bytes;
    if (c->iniUtf16) {
        bytes = "\xff\xfe";
        for (wchar_t ch : value) {
            bytes.push_back(static_cast<char>(ch & 255));
            bytes.push_back(static_cast<char>((ch >> 8) & 255));
        }
    } else
        bytes = (c->iniBom ? std::string("\xef\xbb\xbf") : std::string()) + native::utf8(value);
    // Preserve the original before replacing the explicitly edited file.
    const auto backup = c->iniPath + L".kiki-" + backupTimestamp() + L".bak";
    if (!CopyFileW(c->iniPath.c_str(), backup.c_str(), TRUE)) {
        status(c, L"Could not create the settings backup. The file was not changed.");
        return;
    }
    const auto temporary = c->iniPath + L".kiki-edit-" + std::to_wstring(GetCurrentProcessId());
    std::ofstream out(std::filesystem::path(temporary), std::ios::binary | std::ios::trunc);
    out.write(bytes.data(), bytes.size());
    out.close();
    if (!out || !MoveFileExW(temporary.c_str(), c->iniPath.c_str(),
                             MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(temporary.c_str());
        status(c, L"Windows could not save the VPX settings. Your backup is at " + backup);
        return;
    }
    c->iniOriginal = bytes;
    status(c, L"VPX settings saved. Backup: " + backup);
}
} // namespace

void createPage(Context *c) {
    if (c->category == 4)
        return;
    if (c->category == 5 || c->category == sharedLibraryPage) {
        auto &page = c->forms[c->category];
        if (!page) {
            const bool library = c->category == sharedLibraryPage;
            auto &panel = library ? c->library : c->accounts;
            page = std::make_unique<Form>();
            createForm(c, *page);
            panel = createDownloadAccountsPanel(c->state, page->window, library);
            if (panel) {
                const int height = library ? 276 : 360;
                page->controls.push_back({panel, 0, 0, 0, height, 0});
                page->height = height + 16;
            } else {
                label(*page, L"Finish any Backglass sign-in or download before managing accounts here.",
                      0, 64);
            }
        }
        return;
    }
    if (c->forms[c->category])
        return;
    c->filling = true;
    c->forms[c->category] = std::make_unique<Form>();
    auto &f = *c->forms[c->category];
    createForm(c, f);
    int y = 0;
    auto &s = c->state->workbench;
    if (c->category == 0) {
        section(f, L"Windows startup", y);
        std::wstring startupError;
        const bool startupKnown = native::windows_startup::read(&c->startup, &startupError);
        check(f, StartWithWindows, L"Start Kiki Gadget when I sign in to Windows", c->startup.enabled, y);
        check(f, StartMinimized, L"Start minimized", c->startup.minimized, y, 24);
        EnableWindow(control(c, StartWithWindows), startupKnown);
        EnableWindow(control(c, StartMinimized), startupKnown && c->startup.enabled);
        if (!startupKnown) { label(f, startupError, y, 48); y += 56; }
        section(f, L"Minimize and close", y);
        addChoice(c, f, Minimize, y);
        addToggle(c, f, CloseToTray, y);
        label(f, L"To quit Gadget from the system tray, right-click its icon and choose Exit.", y, 32);
        y += 32;
        section(f, L"ROM display and Toolkit windows", y);
        for (int id : {RememberPlacement, ShowFps, ToolkitTopmost})
            addToggle(c, f, id, y);
    } else if (c->category == 1) {
        section(f, L"File locations", y);
        path(f, L"Visual Pinball executable", VpxPath,
             c->state->setupSelections.selectedVpxExecutable, VpxBrowse, VpxSave, y);
        path(f, L"New-game folder", TablesPath, c->state->setupSelections.selectedTablesDirectory,
             TablesBrowse, TablesSave, y);
        section(f, L"Table selection and filenames", y);
        addChoice(c, f, NewerTables, y);
        label(f, L"Gadget can ask first, switch to the newest file or keep the current file. "
                 L"Refresh still asks before switching.", y, 40);
        y += 44;
        addChoice(c, f, TableFilenames, y);
        section(f, L"Visual Pinball and companion files", y);
        const std::wstring topperIni = vpxSettingsIni(c);
        check(f, TopperWindow,
              L"Show the VPX topper window (topper artwork, LEDs and videos)",
              !topperIni.empty() &&
                  native::vpxsetup::topperWindowEnabled(topperIni), y);
        addToggle(c, f, ProtectEditorSaves, y);
        button(f, ui_text::tableFiles, Companions, 0, y, 250);
    } else if (c->category == 2) {
        section(f, L"Windows display", y);
        const auto displayRow = [&](const wchar_t *title, int id, const wchar_t *action, int actionId) {
            label(f, title, y);
            HWND choice = combo(f, id, y + 25, 196);
            button(f, action, actionId, -184, y + 26, 166);
            y += 76;
            return choice;
        };
        displayRow(L"Monitor", Monitor, L"Refresh displays", MonitorRefresh);
        displayRow(L"Display scaling (DPI)", Scale, L"Apply scaling", ScaleApply);
        HWND rotations = displayRow(L"Screen orientation", Rotation, L"Apply rotation", RotationApply);
        for (const auto *name : native::display_action::orientations)
            SendMessageW(rotations, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name));
        label(f, L"Windows keeps these changes after you restart.", y, 32);
        y += 32;
        section(f, L"Display shortcuts", y);
        label(f, L"In Keybindings, select a display action and choose Configure action "
                 L"to set its monitor and behavior.", y, 40);
        y += 44;
        button(f, L"Configure display shortcuts...", ToggleMonitorSave, 0, y, 252);
        loadMonitors(c);
    } else if (c->category == 3) {
        section(f, L"Game defaults", y);
        for (int id : {Insider, Topper})
            addToggle(c, f, id, y);
        label(f, L"Individual game settings override these defaults.", y, 32);
        y += 32;
        section(f, L"Runtime installation", y);
        label(f, L"Run ROM and VPX select Dynarmic automatically. "
                 L"Use the offline test in Advanced tools to try a game with a copy of your saves.", y, 64);
        y += 72;
        path(f, L"Kiki runtime DLL", RuntimePath, c->state->setupSelections.selectedRuntimeLibrary,
             RuntimeBrowse, RuntimeSave, y);
        check(f, ReplaceRuntime,
              L"Replace the shared runtime when saving a different DLL (a backup is kept)", false,
              y);
        label(f, L"Shared destination: " + sharedRuntimeDestination(c->state), y, 48);
        y += 64;
        section(f, L"Advanced runtime options", y);
        label(f, L"Enter one NAME or NAME=value per line.", y);
        y += 28;
        f.add(L"EDIT", s.runtimeOptions,
              WS_TABSTOP | WS_BORDER | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN,
              RuntimeText, 0, y, 0, 144, 18);
        y += 154;
        button(f, L"Save options", RuntimeTextSave, 0, y, 144);
        y += 48;
        section(f, L"Visual Pinball support", y);
        label(f,
              L"Repair VPX support installs a matched plugin, runtime, graphics and video package.",
              y, 44);
        y += 48;
        check(f, RepairConsent, L"Replace the Kiki support files in the selected VPX installation",
              false, y);
        button(f, L"Repair VPX support", Repair, 0, y, 196);

    } else if (c->category == notificationPage) {
        createNotificationOptions(c, f);
    } else if (c->category == vpxPage) {
        section(f, L"Global configuration file", y);
        label(f, vpxSettingsIni(c), y, 38);
        y += 42;
        label(f,
              L"Stop VPX before editing. Save keeps a backup and refuses to overwrite a file "
              L"changed since it was loaded.",
              y, 48);
        y += 48;
        f.add(L"EDIT", L"",
              WS_TABSTOP | WS_BORDER | WS_VSCROLL | WS_HSCROLL | ES_MULTILINE | ES_AUTOVSCROLL |
                  ES_AUTOHSCROLL | ES_WANTRETURN,
              VpxIniText, 0, y, 0, 310, 18);
        y += 322;
        SendMessageW(control(c, VpxIniText), EM_SETLIMITTEXT, 2 * 1024 * 1024, 0);
        button(f, L"Save settings", VpxIniSave, 0, y, 144);
        button(f, L"Reload from disk", VpxIniReload, 156, y, 160);
        EnableWindow(control(c, VpxIniSave), FALSE);
        loadIni(c);
    }
    native::dialog_chrome::watchButtons(f.window);
    f.layout();
    c->filling = false;
}

bool pageCommand(Context *c, WPARAM command, LPARAM source) {
    if (!c->forms[c->category])
        return false;
    if (notificationOptionsCommand(c, command, source)) return true;
    if (notification(control(c, Companions), command, source, BN_CLICKED)) {
        changeTableCompanionPreference(c->state, c->window);
        return true;
    }
    auto *s = c->state;
    for (const auto &field : choices)
        if (notification(control(c, field.id), command, source, CBN_SELCHANGE)) {
            const int index = SendMessageW(control(c, field.id), CB_GETCURSEL, 0, 0);
            if (index < 0 || index >= static_cast<int>(field.choices.size()))
                return true;
            const auto previousSettings = s->workbench;
            const auto previous = s->workbench.*field.member;
            s->workbench.*field.member = field.choices[index].second;
            if (field.id == NewerTables)
                for (auto &selection : s->workbench.gameSelections) selection.ignoredNewerTable.clear();
            std::wstring error;
            if (!native::workbench::saveSettings(s->paths, s->workbench, &error)) {
                s->workbench = previousSettings;
                for (size_t i = 0; i < field.choices.size(); ++i)
                    if (previous == field.choices[i].second)
                        SendMessageW(control(c, field.id), CB_SETCURSEL, i, 0);
                status(c, error);
            } else {
                if (field.id == NewerTables) c->refreshLibrary = true;
                status(c, L"Saved.");
            }
            return true;
        }
    for (const auto &field : toggles)
        if (notification(control(c, field.id), command, source, BN_CLICKED)) {
            const bool previous = s->workbench.*field.member;
            s->workbench.*field.member = checked(c, field.id);
            std::wstring error;
            if (!native::workbench::saveSettings(s->paths, s->workbench, &error)) {
                s->workbench.*field.member = previous;
                SendMessageW(control(c, field.id), BM_SETCHECK,
                             previous ? BST_CHECKED : BST_UNCHECKED, 0);
                status(c, error);
            } else
                status(c, L"Saved.");
            return true;
        }
    if (notification(control(c, Monitor), command, source, CBN_SELCHANGE)) {
        monitorFields(c);
        return true;
    }
    const int id = LOWORD(command);
    if (!notification(control(c, id), command, source, BN_CLICKED))
        return false;
    std::wstring error;
    if (id == StartWithWindows || id == StartMinimized) {
        auto desired = c->startup;
        desired.enabled = checked(c, StartWithWindows);
        desired.minimized = checked(c, StartMinimized);
        if (native::windows_startup::write(desired, s->paths.executable, &error)) {
            c->startup = desired;
            status(c, desired.enabled ? L"Saved. Gadget will start when you sign in to Windows." : L"Saved. Windows startup is disabled.");
        } else status(c, error);
        SendMessageW(control(c, StartWithWindows), BM_SETCHECK, c->startup.enabled ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessageW(control(c, StartMinimized), BM_SETCHECK, c->startup.minimized ? BST_CHECKED : BST_UNCHECKED, 0);
        EnableWindow(control(c, StartMinimized), c->startup.enabled);
    } else if (id == ToggleMonitorSave) {
        selectCategory(c, 4);
    } else if (id == VpxBrowse || id == TablesBrowse || id == RuntimeBrowse) {
        const int field = id == VpxBrowse ? VpxPath : id == TablesBrowse ? TablesPath : RuntimePath;
        const auto current = text(c, field);
        const auto picker = id == VpxBrowse ? vpxExecutablePicker(native::directoryOf(current))
                            : id == TablesBrowse
                                ? folderPicker(current)
                                : runtimeLibraryPicker(native::directoryOf(current));
        const auto selected = choosePath(c->window, id == TablesBrowse,
                                         id == VpxBrowse      ? L"Choose Visual Pinball executable"
                                         : id == TablesBrowse ? L"Choose the folder for new games"
                                                              : L"Choose a Kiki runtime DLL",
                                         picker);
        if (!selected.empty()) {
            set(c, field, selected);
            status(c, L"Path selected. Choose Save to apply it.");
        }
    } else if (id == VpxSave) {
        if (!requireIdle(c))
            return true;
        const auto value = text(c, VpxPath);
        if (!native::regularFile(value)) {
            status(c, L"Choose an existing Visual Pinball executable.");
            return true;
        }
        if (!native::visual_pinball_update::installedRevision(value, nullptr)) {
            status(c, native::visual_pinball_update::installationVersionProblem(value));
            return true;
        }
        if (rememberSelectedVpxExecutable(s, value, &error)) {
            if (vpxSupportReady(value))
                adoptInstalledVpxRuntime(s, value);
            refreshVpxStatus(s);
            status(c, L"Visual Pinball location saved.");
        } else
            status(c, error);
    } else if (id == TablesSave) {
        if (!requireIdle(c))
            return true;
        const auto value = text(c, TablesPath);
        std::error_code ec;
        if (!std::filesystem::is_directory(value, ec)) {
            status(c, L"Choose an existing folder for new games.");
            return true;
        }
        if (rememberSelectedTablesDirectory(s, value, &error)) {
            setControlText(s->window, IdSimpleTablesRoot, value);
            c->refreshLibrary = true;
            status(c, L"New-game folder saved. The library will refresh when Options closes.");
        } else
            status(c, error);
    } else if (id == RuntimeSave) {
        if (configureSelectedRuntime(s, text(c, RuntimePath), checked(c, ReplaceRuntime), &error)) {
            set(c, RuntimePath, s->setupSelections.selectedRuntimeLibrary);
            SendMessageW(control(c, ReplaceRuntime), BM_SETCHECK, BST_UNCHECKED, 0);
            status(c, L"Runtime saved and its load check passed.");
        } else
            status(c, error);
    } else if (id == RuntimeTextSave) {
        auto value = text(c, RuntimeText);
        for (auto option : {native::workbench::RuntimeToggle::InsiderConnected,
                            native::workbench::RuntimeToggle::Topper,
                            native::workbench::RuntimeToggle::FactoryConfigInvalid,
                            native::workbench::RuntimeToggle::QrReaderDisconnected})
            value = native::rom_launch::removeRuntimeOption(value, option);
        const auto previous = s->workbench.runtimeOptions;
        s->workbench.runtimeOptions = value;
        if (!native::workbench::saveSettings(s->paths, s->workbench, &error)) {
            s->workbench.runtimeOptions = previous;
            status(c, error);
        } else {
            s->settings.runtimeOptions = value;
            setControlText(s->window, IdSimpleRuntimeOptions, value);
            set(c, RuntimeText, value);
            status(c, L"Runtime options saved for the next game start. Machine-state choices use "
                      L"their dedicated controls.");
        }
    } else if (id == TopperWindow) {
        const std::wstring ini = vpxSettingsIni(c);
        const bool wanted = checked(c, TopperWindow);
        bool applied = false;
        if (!requireIdle(c)) {
        } else if (ini.empty()) {
            status(c, L"Save a Visual Pinball executable first so its settings file can be found.");
        } else if (wanted ? native::vpxsetup::enableTopperWindow(ini, &error)
                          : native::vpxsetup::disableTopperWindow(ini, &error)) {
            applied = true;
            status(c, wanted ? L"VPX will show its Topper window from the next launch."
                             : L"VPX will keep its Topper window hidden.");
        } else
            status(c, error);
        if (!applied)
            SendMessageW(control(c, TopperWindow), BM_SETCHECK,
                         !ini.empty() && native::vpxsetup::topperWindowEnabled(ini)
                             ? BST_CHECKED : BST_UNCHECKED, 0);
    } else if (id == MonitorRefresh)
        loadMonitors(c);
    else if (id == ScaleApply || id == RotationApply) {
        const int index = SendMessageW(control(c, Monitor), CB_GETCURSEL, 0, 0);
        if (index < 0 || index >= static_cast<int>(c->monitors.size()))
            return true;
        const auto monitor = c->monitors[index];
        native::display_action::Action action;
        action.behavior = native::display_action::Behavior::Set;
        action.monitorPath = monitor.monitorPath;
        if (id == RotationApply) {
            const int rotation = SendMessageW(control(c, Rotation), CB_GETCURSEL, 0, 0);
            if (rotation < 0)
                return true;
            action.first = rotation * 90;
        } else {
            const int scale = SendMessageW(control(c, Scale), CB_GETCURSEL, 0, 0);
            if (scale < 0 || scale >= static_cast<int>(c->scales.size()))
                return true;
            action.kind = native::display_action::Kind::Scaling;
            action.first = c->scales[scale];
        }
        const bool ok = native::display::applyAction(action, &error);
        loadMonitors(c);
        status(c, ok ? L"Display setting applied." : error);
    } else if (id == Repair) {
        if (!requireIdle(c))
            return true;
        if (findVpxExecutable(s).empty()) {
            status(c, L"Save a Visual Pinball executable on Files & downloads first.");
            return true;
        }
        if (!checked(c, RepairConsent)) {
            status(c, L"Enable replacement of the support files above before starting a repair.");
            return true;
        }
        s->vpxSetupInline = true;
        s->vpxSetupStatusTarget = GetDlgItem(c->window, kHint);
        installVpxSupport(s);
        if (s->vpxSetupRunning.load()) status(c, L"Installing the matched VPX support package...");
    } else if (id == VpxIniSave)
        saveIni(c);
    else if (id == VpxIniReload)
        loadIni(c);
    else
        return false;
    return true;
}
} // namespace kiki::gadget_app::options
