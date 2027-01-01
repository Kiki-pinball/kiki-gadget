#include "KikiGadgetOperations.h"
#include "CardCommandHelp.h"
#include "EditionUpdate.h"
#include "modules/updates/sources/PipelineUpdate.h"
#include "platform/windows/SingleInstance.h"
#include "modules/workspace/shell/DialogTabNavigation.h"

namespace kiki::gadget_app {

void logStartupStage(AppState *state, const wchar_t *stage) {
    FILETIME created{}, exited{}, kernel{}, user{};
    if (!state || !state->settings.debugLogs ||
        !GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel,
                         &user))
        return;
    FILETIME now{};
    GetSystemTimeAsFileTime(&now);
    ULARGE_INTEGER start{}, current{};
    start.LowPart = created.dwLowDateTime;
    start.HighPart = created.dwHighDateTime;
    current.LowPart = now.dwLowDateTime;
    current.HighPart = now.dwHighDateTime;
    const unsigned long long milliseconds =
        (current.QuadPart - start.QuadPart) / 10000ULL;
    state->log.write(L"[startup] " + std::wstring(stage) + L" at " +
                     std::to_wstring(milliseconds) + L" ms");
}

int runWindow(HINSTANCE instance, AppState *state, int showCommand,
              bool autoStart, const std::wstring &replayLogPath,
              native::single_instance::Guard &instanceGuard) {
    WNDCLASSEXW detailClass{};
    detailClass.cbSize = sizeof(detailClass);
    detailClass.lpfnWndProc = detailProcedure;
    detailClass.hInstance = instance;
    detailClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    detailClass.hbrBackground = nullptr;
    detailClass.lpszClassName = kDetailClass;
    if (!RegisterClassExW(&detailClass) &&
        GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return 1;

    WNDCLASSEXW gameGalleryClass{};
    gameGalleryClass.cbSize = sizeof(gameGalleryClass);
    gameGalleryClass.lpfnWndProc = gameGalleryProcedure;
    gameGalleryClass.hInstance = instance;
    gameGalleryClass.hCursor = LoadCursorW(nullptr, IDC_HAND);
    gameGalleryClass.hbrBackground = nullptr;
    gameGalleryClass.cbWndExtra = sizeof(LONG_PTR) * 4;
    gameGalleryClass.lpszClassName = kGameGalleryClass;
    if (!RegisterClassExW(&gameGalleryClass) &&
        GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return 1;

    WNDCLASSEXW releaseNotesClass{};
    releaseNotesClass.cbSize = sizeof(releaseNotesClass);
    releaseNotesClass.lpfnWndProc = releaseNotesProcedure;
    releaseNotesClass.hInstance = instance;
    releaseNotesClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    releaseNotesClass.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(101));
    releaseNotesClass.hbrBackground = nullptr;
    releaseNotesClass.lpszClassName = kReleaseNotesClass;
    if (!RegisterClassExW(&releaseNotesClass) &&
        GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return 1;

    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = windowProcedure;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(101));
    windowClass.hIconSm = windowClass.hIcon;
    windowClass.hbrBackground = nullptr;
    windowClass.lpszClassName = kWindowClass;
    if (!RegisterClassExW(&windowClass) &&
        GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return 1;

    const UINT initialDpi = GetDpiForSystem();
    const std::wstring productTitle =
        std::wstring(kProductName) + L" " + versionText();
    HWND window = CreateWindowExW(
        0, kWindowClass, productTitle.c_str(), kMainWindowStyle, CW_USEDEFAULT,
        CW_USEDEFAULT, dpiPixels(initialDpi, 1280), dpiPixels(initialDpi, 800),
        nullptr, nullptr, instance, state);
    if (!window) return 1;
    std::wstring activationError;
    if (!instanceGuard.attach(window, &activationError)) {
        state->log.write(activationError);
        native::notice::show(window, activationError.c_str(), L"Could not open Gadget", MB_OK | MB_ICONERROR);
        DestroyWindow(window);
        return 1;
    }
    native::custom_window_chrome::setNativeTitle(window, productTitle.c_str());
    const UINT windowDpi = GetDpiForWindow(window);
    HMONITOR monitor = MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
    MONITORINFO monitorInfo{};
    monitorInfo.cbSize = sizeof(monitorInfo);
    if (GetMonitorInfoW(monitor, &monitorInfo)) {
        const int availableWidth = monitorInfo.rcWork.right -
                                   monitorInfo.rcWork.left;
        const int availableHeight = monitorInfo.rcWork.bottom -
                                    monitorInfo.rcWork.top;
        const int targetWidth = std::min(dpiPixels(windowDpi, 1280),
                                         availableWidth);
        const int targetHeight = std::min(dpiPixels(windowDpi, 800),
                                          availableHeight);
        SetWindowPos(window, nullptr,
                     monitorInfo.rcWork.left +
                         (availableWidth - targetWidth) / 2,
                     monitorInfo.rcWork.top +
                         (availableHeight - targetHeight) / 2,
                     targetWidth, targetHeight,
                     SWP_NOACTIVATE | SWP_NOZORDER);
    }
    if (showCommand == SW_SHOWMINNOACTIVE && state->workbench.minimizePreference != L"taskbar")
        minimizeMainWindowToTray(state);
    else ShowWindow(window, showCommand);
    UpdateWindow(window);
    logStartupStage(state, L"launchpad shown");
    state->startupAutoStart = autoStart;
    state->startupReplayLog = replayLogPath;
    beginStartupLibrary(state);

    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        const auto dispatchedAt = state->settings.debugLogs ? GetTickCount64() : 0;
        if (!native::stern::translateTableSetupMessage(&message) &&
            !native::tool_keyboard::translateTabNavigation(&message) &&
            !IsDialogMessageW(window, &message)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        const auto duration = dispatchedAt ? GetTickCount64() - dispatchedAt : 0;
        if (duration >= 100) {
            wchar_t windowClass[128]{};
            GetClassNameW(message.hwnd, windowClass, static_cast<int>(std::size(windowClass)));
            state->log.write(L"[ui] slow dispatch class=" + std::wstring(windowClass) +
                L" control=" + std::to_wstring(GetDlgCtrlID(message.hwnd)) +
                L" message=" + std::to_wstring(message.message) +
                L" elapsed_ms=" + std::to_wstring(duration));
        }
    }
    return static_cast<int>(message.wParam);
}

int runHeadless(AppState *state) {
    std::wstring error;
    const kiki::native::ic::Identity player =
        kiki::native::ic::activePlayerIdentity(state->paths);
    if (!state->runtime->start(state->paths, state->settings, &state->log,
                              &error, player.uuid, player.name,
                              player.avatar, player.color)) {
        state->log.write(L"Headless start failed: " + error);
        writeConsole(error + L"\r\n", true);
        return 1;
    }
    state->log.write(L"Headless runtime started.");
    const ULONGLONG started = GetTickCount64();
    while (state->runtime->running()) {
        if (state->runForMilliseconds &&
            GetTickCount64() - started >= state->runForMilliseconds)
            break;
        Sleep(20);
    }
    bool failed = false;
    const std::wstring finalState = state->runtime->stateText(&failed);
    state->runtime->stop();
    state->log.write(L"Headless runtime ended: " + finalState);
    writeConsole(L"Runtime ended: " + finalState + L"\r\n", failed);
    return failed ? 1 : 0;
}

bool runUpdateHelperCommand(const std::vector<std::wstring> &arguments,
                            int *exitCode) {
    if (arguments.size() < 2 || arguments[1] != L"--apply-product-update")
        return false;
    *exitCode = 6;
    if (arguments.size() != 5 || arguments[3] != L"--wait-pid") return true;
    wchar_t *end = nullptr;
    const unsigned long parsedPid = wcstoul(arguments[4].c_str(), &end, 10);
    if (!end || *end || !parsedPid || parsedPid == GetCurrentProcessId())
        return true;
    HANDLE parent = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(parsedPid));
    if (parent) {
        const DWORD wait = WaitForSingleObject(parent, 5 * 60 * 1000);
        CloseHandle(parent);
        if (wait != WAIT_OBJECT_0) return true;
    } else if (GetLastError() != ERROR_INVALID_PARAMETER) {
        return true;
    }
    kiki::native::update::UpdateJournal journal;
    std::wstring error;
    if (!kiki::native::update::readUpdateJournal(arguments[2], &journal,
                                                  &error)) {
        writeConsole(error + L"\r\n", true);
        return true;
    }
    kiki::native::SessionLog log;
    const std::wstring helperLog = kiki::native::joinPath(
        journal.pendingDirectory, L"update-helper.log");
    log.open(helperLog, nullptr);
    log.write(L"Applying verified native update after parent process exit");
    const auto restartApplication = [&journal, &log]() {
        const std::wstring working =
            kiki::native::directoryOf(journal.applicationExecutable);
        std::wstring command = L"\"" + journal.applicationExecutable + L"\"";
        std::vector<wchar_t> mutableCommand(command.begin(), command.end());
        mutableCommand.push_back(L'\0');
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};
        if (CreateProcessW(journal.applicationExecutable.c_str(),
                           mutableCommand.data(), nullptr, nullptr, FALSE, 0,
                           nullptr, working.c_str(), &startup, &process)) {
            CloseHandle(process.hThread);
            CloseHandle(process.hProcess);
            return true;
        }
        log.write(L"Kiki could not be restarted: " +
                  kiki::native::windowsError(GetLastError()));
        return false;
    };
    if (!kiki::native::pipeline::installPrepared(journal, error)) {
        log.write(L"Native update failed and rollback was attempted: " + error);
        writeConsole(error + L"\r\n", true);
        /* Bring the rolled-back application straight back: a user left with
         * nothing on screen relaunches by hand, sees the same offer, and is
         * in the loop the attempt records exist to break. The restarted
         * Kiki reports the recorded failure instead. */
        restartApplication();
        return true;
    }
    log.write(L"Native update installed successfully; temporary rollback files removed");
    const fs::path stagedNotes =
        fs::path(journal.pendingDirectory) / L"release-notes.txt";
    const fs::path installedNotes =
        fs::path(journal.pendingDirectory).parent_path() /
        L"last-release-notes.txt";
    if (fs::exists(stagedNotes) &&
        !MoveFileExW(stagedNotes.c_str(), installedNotes.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        log.write(L"Update installed, but release notes could not be published: " +
                  kiki::native::windowsError(GetLastError()));
    if (!restartApplication())
        log.write(L"Update succeeded, but Kiki did not come back by itself.");
    // The restarted application removes the helper and journal after this
    // process exits. Keep the journal until then so cleanup can be retried.
    *exitCode = 0;
    return true;
}

std::wstring commandLineUsage() {
    // Only an edition with its own update source has its commands.
    const std::wstring edition = kiki::edition_update::available()
        ? L"  kiki-gadget.exe [--headless-data-dir DIR] --check-edition-update | --apply-edition-update\r\n"
          L"  kiki-gadget.exe [--headless-data-dir DIR] --check-edition-support | --install-edition-support\r\n"
        : L"";
    return std::wstring(L"Usage:\r\n"
           L"  kiki-gadget.exe\r\n"
           L"  kiki-gadget.exe --diagnose\r\n"
           L"  kiki-gadget.exe --run-rom --game FILE --sysroot ROOT --state DIR "
           L"--profile GAME/VERSION [--runtime-library DLL] [--no-video] "
           L"[--headless | --display-only] [--run-for=SECONDS]\r\n"
           L"  kiki-gadget.exe --replay-log FILE\r\n"
           L"  kiki-gadget.exe --start-minimized\r\n"
           L"  kiki-gadget.exe --check-update HTTPS_URL#sha256=... "
           L"[--publisher-key FILE]\r\n"
           L"  kiki-gadget.exe --apply-update HTTPS_URL#sha256=... "
           L"[--publisher-key FILE]\r\n"
           L"  kiki-gadget.exe --extract install-rom PACKAGE.kiki-rom "
           L"ROM_FOLDER\r\n"
           L"  kiki-gadget.exe --extract IMAGE parts\r\n"
           L"  kiki-gadget.exe --extract IMAGE extractall DESTINATION" KIKI_CARD_KEY_USAGE L"\r\n"
           L"  kiki-gadget.exe --extract IMAGE romset ROM_FOLDER" KIKI_CARD_KEY_USAGE L"\r\n"
           L"  kiki-gadget.exe --extract convert-rom OLD_ROOT MATCHING_IMAGE\r\n") + edition;
}

}  // namespace kiki::gadget_app
