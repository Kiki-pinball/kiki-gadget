#include "KikiGadgetOperations.h"
#include "app/GadgetVersionText.h"
#include "platform/windows/PopupMenu.h"

namespace kiki::gadget_app {

namespace {

constexpr UINT kTrayOpenCommand = 1;
constexpr UINT kTrayExitCommand = 2;

}  // namespace

std::wstring versionText() {
    std::wstring value;
    const char *version = KIKI_GADGET_VERSION;
    while (*version) value.push_back(static_cast<unsigned char>(*version++));
    return value;
}

void usePollTimerInterval(AppState *state, UINT milliseconds) {
    if (!state || !state->window ||
        state->pollTimerIntervalMilliseconds == milliseconds)
        return;
    SetTimer(state->window, kPollTimer, milliseconds, nullptr);
    state->pollTimerIntervalMilliseconds = milliseconds;
}

void usePollTimerIntervalAppropriateForVisibleWork(AppState *state) {
    if (!state) return;
    if (state->runtime->running()) {
        usePollTimerInterval(state, 16);
        return;
    }
    if (state->romStart.busy() || (state->vpxSaveSnapshot.busy() || state->vpxLaunchPreparation.busy()) || state->vpxLoading || state->vpxStatusRefresh.busy() || state->libraryRefresh.busy() || state->gameTableRefresh.busy() ||
        state->tableIntegrationScan.busy() || state->selectedGamePreparation.busy() ||
        state->tableAvailabilityCheck.busy() ||
        state->dashboardArtwork.busy()) { usePollTimerInterval(state, 100); return; }
    if (state->systemStopping || state->workspaceWindows.anyVisible()) {
        usePollTimerInterval(state, 50);
        return;
    }
    /* An open login scanner is serviced from this timer, and a second of
     * lag between presenting a QR and the game answering reads as broken. */
    usePollTimerInterval(state, state->loginScanner.isOpen() ? 100 : 1000);
}

void removeMainWindowTrayIcon(AppState *state) {
    if (!state || !state->mainWindowIsInTray) return;
    NOTIFYICONDATAW icon{};
    icon.cbSize = sizeof(icon);
    icon.hWnd = state->window;
    icon.uID = kTrayIconId;
    Shell_NotifyIconW(NIM_DELETE, &icon);
    state->mainWindowIsInTray = false;
}

bool addMainWindowTrayIcon(AppState *state) {
    if (!state || state->mainWindowIsInTray) return state != nullptr;
    NOTIFYICONDATAW icon{};
    icon.cbSize = sizeof(icon);
    icon.hWnd = state->window;
    icon.uID = kTrayIconId;
    icon.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    icon.uCallbackMessage = kTrayIconMessage;
    icon.hIcon = reinterpret_cast<HICON>(
        GetClassLongPtrW(state->window, GCLP_HICON));
    wcscpy_s(icon.szTip, L"Kiki");
    if (!Shell_NotifyIconW(NIM_ADD, &icon)) return false;
    icon.uVersion = NOTIFYICON_VERSION_4;
    Shell_NotifyIconW(NIM_SETVERSION, &icon);
    state->mainWindowIsInTray = true;
    return true;
}

void restoreMainWindowFromTray(AppState *state) {
    if (!state) return;
    removeMainWindowTrayIcon(state);
    ShowWindow(state->window, IsIconic(state->window) ? SW_RESTORE : SW_SHOW);
    const HWND popup = GetLastActivePopup(state->window);
    SetForegroundWindow(popup && IsWindowVisible(popup) ? popup : state->window);
    PostMessageW(state->window, kShowReleaseNotesMessage, 0, 0);
}

void showMainWindowTrayMenu(AppState *state) {
    if (!state || !state->window || !state->mainWindowIsInTray) return;
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING, kTrayOpenCommand, L"Open");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kTrayExitCommand, L"Exit");
    SetMenuDefaultItem(menu, kTrayOpenCommand, FALSE);
    POINT cursor{};
    GetCursorPos(&cursor);
    SetForegroundWindow(state->window);
    const UINT command = kiki::native::PopupMenu(
        state->window, menu, state->workbench.launchpadPalette).choose(cursor, TPM_RIGHTBUTTON | TPM_NONOTIFY);
    /* Required by the Windows notification-area contract so the menu closes
     * completely when the user clicks somewhere else. */
    PostMessageW(state->window, WM_NULL, 0, 0);
    if (command == kTrayOpenCommand)
        restoreMainWindowFromTray(state);
    else if (command == kTrayExitCommand)
        closeMainWindow(state);
}

namespace {

// Shows the minimize-destination chooser. Returns "tray", "taskbar", or an
// empty string when dismissed; `current` preselects the last choice.
std::wstring askMinimizeDestination(AppState *state,
                                    const std::wstring &current) {
    const int destination = kiki::native::choice::show(
        state->window, L"Minimize Kiki", L"Where should Kiki go?",
        L"Only the main Kiki window is affected. Pinned and specialist windows stay open. Kiki remembers this choice; change it later from Setup.",
        {{1, L"System tray", L"Hide the main window; click the Kiki tray icon to restore it."},
         {2, L"Taskbar", L"Minimize the main window normally."}},
        current == L"taskbar" ? 2 : 1, dialogTheme(state));
    if (destination == kiki::native::choice::kDismissed) return {};
    return destination == 1 ? std::wstring(L"tray") : std::wstring(L"taskbar");
}

}  // namespace

void minimizeMainWindow(AppState *state) {
    if (!state) return;
    std::wstring preference = state->workbench.minimizePreference;
    if (preference != L"tray" && preference != L"taskbar") {
        preference = askMinimizeDestination(state, preference);
        if (preference.empty()) return;
        state->workbench.minimizePreference = preference;
        kiki::native::workbench::saveSettings(state->paths, state->workbench,
                                              nullptr);
    }
    if (preference == L"tray") {
        if (addMainWindowTrayIcon(state)) {
            ShowWindow(state->window, SW_HIDE);
            return;
        }
        kiki::native::notice::show(state->window,
                    L"Windows could not add the Kiki tray icon. The main window will minimize to the taskbar instead.",
                    L"System tray is unavailable", MB_OK | MB_ICONWARNING);
    }
    ShowWindow(state->window, SW_MINIMIZE);
}

void minimizeMainWindowToTray(AppState *state) {
    if (!state) return;
    if (addMainWindowTrayIcon(state)) ShowWindow(state->window, SW_HIDE);
    else {
        state->log.write(L"Windows could not add the tray icon; minimizing to the taskbar.");
        ShowWindow(state->window, SW_SHOWMINNOACTIVE);
    }
}

void userCloseMainWindow(AppState *state) {
    if (state && state->workbench.closeToTray) minimizeMainWindowToTray(state);
    else if (state) closeMainWindow(state);
}

void changeMinimizePreference(AppState *state) {
    if (!state) return;
    const std::wstring preference =
        askMinimizeDestination(state, state->workbench.minimizePreference);
    if (preference.empty()) return;
    state->workbench.minimizePreference = preference;
    kiki::native::workbench::saveSettings(state->paths, state->workbench,
                                          nullptr);
}

}  // namespace kiki::gadget_app
