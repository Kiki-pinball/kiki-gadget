#include "UiStrings.h"
#include "KikiGadgetOperations.h"
#include "platform/windows/PopupMenu.h"

#include "../modules/diagnostics/logs/LogLocations.h"

#include <fstream>
#include <iterator>

namespace kiki::gadget_app {

// One deliberately global switch: the button reflects the app-wide debug
// setting that every local Test Boot uses, and toggling it also writes the
// selected table's sidecar so a VPX session of that table follows along.
void refreshDebugLogsControl(AppState *state,
                             const kiki::native::TableEntry *table) {
    HWND button = GetDlgItem(state->window, IdSimpleDebugLogs);
    HWND openButton = GetDlgItem(state->window, IdSimpleOpenLogs);
    const bool available = table != nullptr;
    const bool enabled = state->settings.debugLogs;
    SetWindowTextW(button, enabled ? L"Global debug: On"
                                   : L"Global debug: Off");
    SetWindowLongPtrW(button, GWLP_USERDATA, enabled ? 1 : 0);
    EnableWindow(button, available);
    EnableWindow(openButton, available);
    InvalidateRect(button, nullptr, TRUE);
    InvalidateRect(openButton, nullptr, TRUE);
}

void toggleDebugLogs(AppState *state) {
    const auto *table = selectedSimpleTable(state);
    if (!table) return;
    const bool enabled = state->settings.debugLogs;
    std::wstring error;
    const auto ini = kiki::native::managed_vpx::existingTableSidecar(selectedTableFile(state, *table));
    if (!ini.empty() &&
        !kiki::native::maintenance::setIniBoolean(
            ini, "Plugin.Kiki", "Debug", !enabled, &error)) {
        kiki::native::notice::show(state->window, error.c_str(),
                    L"Debug logging was not changed", MB_OK | MB_ICONERROR);
        return;
    }
    state->settings.debugLogs = !enabled;
    kiki::native::saveLaunchSettings(state->paths, state->settings, nullptr);
    if (state->runtime->running())
        kiki::native::configureRuntimeDebugEnvironment(!enabled);
    state->log.write(L"[launchpad] global debug logs " +
                     std::wstring(enabled ? L"disabled" : L"enabled") +
                     L"; sidecar Debug updated for " + table->title);
    refreshDebugLogsControl(state, table);
}

namespace {

std::wstring readTextFile(const std::wstring &path) {
    std::ifstream input(std::filesystem::path(path), std::ios::binary);
    if (!input) return {};
    const std::string bytes((std::istreambuf_iterator<char>(input)),
                            std::istreambuf_iterator<char>());
    return kiki::native::wide(bytes);
}

std::wstring environmentValue(const wchar_t *name) {
    std::vector<wchar_t> buffer(32768);
    const DWORD length = GetEnvironmentVariableW(
        name, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (!length || length >= buffer.size()) return {};
    return std::wstring(buffer.data(), length);
}

// The VPX plugin owns VPX-session run logs; resolve the location it actually
// writes to instead of guessing a gadget-specific folder.
std::wstring vpxRunLogDirectory(AppState *state,
                                const kiki::native::TableEntry &table) {
    const std::wstring &vpxExecutable =
        state->setupSelections.selectedVpxExecutable;
    const auto ini = kiki::native::managed_vpx::existingTableSidecar(selectedTableFile(state, table));
    const auto root = kiki::native::log_locations::vpxRunDirectory(
        ini.empty() ? std::wstring() : readTextFile(ini),
        vpxExecutable.empty() ? std::wstring()
                              : kiki::native::directoryOf(vpxExecutable),
        environmentValue(L"APPDATA"),
        [](const std::wstring &path) {
            return kiki::native::regularFile(path);
        });
    LaunchSettings launch;
    const auto romRoot = selectedRomRoot(state, table);
    if (romRoot.empty() || !settingsFromRoot(inspectRootForListing(state, romRoot),
                                            table, state->paths, &launch,
                                            *kiki::native::runtimeMachineProfiles(state->probe.path)))
        return root;
    return kiki::native::log_locations::vpxSessionDirectory(root, launch.profileId);
}

// Local Test Boot run logs live in the runs tree beside the game's writable
// state directory.
std::wstring localRunsRootForTable(AppState *state,
                                   const kiki::native::TableEntry &table) {
    const std::wstring rootPath = selectedRomRoot(state, table);
    if (rootPath.empty()) return {};
    LaunchSettings launch;
    if (!settingsFromRoot(inspectRootForListing(state, rootPath), table,
                          state->paths, &launch, *kiki::native::runtimeMachineProfiles(state->probe.path)))
        return {};
    const std::wstring vpxState = selectedVpxLaunchPaths(state, table).statePath;
    if (!vpxState.empty()) launch.statePath = vpxState;
    return kiki::native::log_locations::localRunsRoot(launch.statePath,
                                                      launch.profileId);
}

}  // namespace

namespace {
struct LogSource { std::wstring title, path; bool directory = false; };
std::vector<LogSource> logSources(AppState *state) {
    const auto preferences = kiki::native::log_locations::vpxPreferencesDirectory(
        kiki::native::directoryOf(findVpxExecutable(state)), environmentValue(L"APPDATA"),
        [](const std::wstring &path) { return kiki::native::regularFile(path); });
    std::vector<LogSource> sources{{L"Gadget session log", state->log.path()},
        {L"VPX log", preferences.empty() ? std::wstring() : kiki::native::joinPath(preferences, L"vpinball.log")}};
    if (const auto *table = selectedSimpleTable(state)) {
        if (!selectedTableFile(state, *table).empty())
            sources.push_back({L"Selected game's VPX logs", vpxRunLogDirectory(state, *table), true});
        const auto root = localRunsRootForTable(state, *table);
        const auto latest = kiki::native::log_locations::newestRunDirectory(root);
        if (!root.empty()) sources.push_back({L"Selected game's ROM test logs", latest.empty() ? root : latest, true});
    }
    return sources;
}
}

void showLogsMenu(AppState *state) {
    if (!state) return;
    const auto sources = logSources(state);
    HMENU menu = CreatePopupMenu();
    for (size_t i = 0; i < sources.size(); ++i) {
        HMENU actions = CreatePopupMenu();
        AppendMenuW(actions, MF_STRING, 30000 + i * 2, sources[i].directory ? L"Open folder" : L"Open in editor");
        AppendMenuW(actions, MF_STRING, 30001 + i * 2, L"View live...");
        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(actions), sources[i].title.c_str());
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, 30100, L"Choose a log to view live...");
    POINT point{};
    GetCursorPos(&point);
    const int command = kiki::native::PopupMenu(
        state->window, menu, state->workbench.launchpadPalette).choose(point);
    if (!command) return;
    if (command == 30100) {
        const auto path = choosePath(state->window, false, L"Choose a log to view live",
            {state->paths.logDirectory, L"Log files", L"*.log;*.txt;*.jsonl"});
        if (!path.empty()) state->workspaceWindows.showLiveLog(path);
        return;
    }
    const size_t index = (command - 30000) / 2;
    if (index >= sources.size()) return;
    const auto &source = sources[index];
    const bool live = (command - 30000) % 2 != 0;
    if (source.path.empty()) {
        kiki::native::notice::show(state->window, L"The log location is not available until this game is configured.",
            L"Log location unavailable", MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (live) {
        const auto path = source.directory ? choosePath(state->window, false, L"Choose a game log to view live",
            {source.path, L"Log files", L"*.log;*.txt;*.jsonl"}) : source.path;
        if (!path.empty()) state->workspaceWindows.showLiveLog(path);
        return;
    }
    std::error_code error;
    if (!std::filesystem::exists(source.path, error)) {
        kiki::native::notice::show(state->window,
            (L"This log has not been created yet. Run the selected game first.\r\n\r\n" + source.path).c_str(),
            source.title.c_str(), MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (source.directory) {
        const auto local = environmentValue(L"LOCALAPPDATA");
        if (!local.empty()) (void)kiki::native::log_locations::collectExistingCrashDump(
            source.path, kiki::native::joinPath(local, L"CrashDumps"));
    }
    if (reinterpret_cast<INT_PTR>(ShellExecuteW(state->window, L"open", source.path.c_str(),
            nullptr, nullptr, SW_SHOWNORMAL)) <= 32)
        kiki::native::notice::show(state->window, (L"Windows could not open:\r\n" + source.path).c_str(),
            source.title.c_str(), MB_OK | MB_ICONERROR);
}
}  // namespace kiki::gadget_app
