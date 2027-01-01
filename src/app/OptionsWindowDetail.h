#pragma once

#include "KikiGadgetOperations.h"
#include "modules/download_accounts/GoogleDriveAccount.h"
#include "platform/windows/DisplayControl.h"
#include "platform/windows/OptionsForm.h"
#include "platform/windows/WindowsStartup.h"

namespace kiki::gadget_app::options {
constexpr int kCategories = 7800, kRows = 7801, kKeyboard = 7802, kGamepad = 7803,
              kClearKeyboard = 7804, kClearGamepad = 7805, kPlayer = 7806, kHint = 7808,
              kTestAction = 7813, kClose = 7809, kHeaderClose = 7810, kMinimize = 7811, kMaximize = 7812;
inline constexpr int kSection = 7814, kDescription = 7815, kTableSync = 7816;
inline constexpr wchar_t tableSyncTitle[] = L"Sync table folders once";
enum Field {
    Minimize = 7900,
    RememberPlacement,
    ToolkitTopmost,
    ShowFps,
    VpxPath,
    VpxBrowse,
    VpxSave,
    TablesPath,
    TablesBrowse,
    TablesSave,
    Backglass,
    Companions,
    Monitor,
    Scale,
    ScaleApply,
    Rotation,
    RotationApply,
    MonitorRefresh,
    Insider,
    Topper,
    RuntimePath,
    RuntimeBrowse,
    RuntimeSave,
    ReplaceRuntime,
    RuntimeText,
    RuntimeTextSave,
    Repair,
    RepairConsent,
    VpxIniText,
    VpxIniSave,
    VpxIniReload,
    PlayerChoice,
    StartWithWindows,
    StartMinimized,
    CloseToTray,
    ToggleMonitorSave,
    ToggleMonitorLabel,
    TopperWindow,
    NewerTables,
    TableFilenames
};
inline constexpr int filesPage = 1, vpxPage = 6, notificationPage = 7, sharedLibraryPage = 8;
// Shared Library is the last page and exists only in builds that configure it.
inline int visiblePageCount() {
    return *kiki::native::google_drive::kGatewayUrl ? sharedLibraryPage + 1 : sharedLibraryPage;
}
struct Context {
    AppState *state = nullptr;
    HWND window = nullptr, rows = nullptr, accounts = nullptr, library = nullptr;
    int category = 0;
    std::array<std::unique_ptr<kiki::native::options_form::Form>, sharedLibraryPage + 1> forms;
    std::vector<kiki::native::display::Monitor> monitors;
    std::vector<unsigned> scales;
    std::vector<std::wstring> playerIds;
    bool filling = false, refreshLibrary = false;
    bool repairStarted = false;
    kiki::native::windows_startup::State startup;
    std::wstring iniPath;
    std::string iniOriginal;
    bool iniUtf16 = false, iniBom = false;
    HBRUSH background = nullptr, field = nullptr;
    kiki::native::tool_theme::Theme chromeTheme;
};
HWND createControl(Context *context, HWND parent, const wchar_t *kind, const wchar_t *text,
                   DWORD style, int id);
void status(Context *context, const std::wstring &text);
void beginTableFolderSync(Context *context);
void createPage(Context *context);
void section(kiki::native::options_form::Form &form, const wchar_t *title, int &y);
void createNotificationOptions(Context *context, kiki::native::options_form::Form &form);
bool notificationOptionsCommand(Context *context, WPARAM command, LPARAM source);
bool pageCommand(Context *context, WPARAM command, LPARAM source);
void layout(Context *context);
void refillKeys(Context *context);
void selectCategory(Context *context, int category);
void updatePlayerChoice(Context *context);
} // namespace kiki::gadget_app::options
