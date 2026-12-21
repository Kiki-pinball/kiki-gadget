#include "KikiGadgetOperations.h"
#include "EditionUpdate.h"
#include "UpdatePreviewWindow.h"
#include "platform/windows/style/Style.h"
#include "platform/windows/dialogs/DialogText.h"
#include "modules/game_import/stern_download_window/SternDownloadWindow.h"
#include "modules/workspace/shell/DialogChrome.h"

namespace kiki::gadget_app {

bool writeSmallUtf8File(const std::wstring &path, const std::wstring &text) {
    const std::string bytes = kiki::native::utf8(text);
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr,
                              CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const bool ok = bytes.size() <= MAXDWORD &&
        WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()),
                  &written, nullptr) && written == bytes.size() &&
        FlushFileBuffers(file);
    CloseHandle(file);
    if (!ok) DeleteFileW(path.c_str());
    return ok;
}

bool readSmallUtf8File(const std::wstring &path, std::wstring *text) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                              nullptr);
    LARGE_INTEGER size{};
    if (file == INVALID_HANDLE_VALUE || !GetFileSizeEx(file, &size) ||
        size.QuadPart <= 0 || size.QuadPart > 256 * 1024) {
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
        return false;
    }
    std::string bytes(static_cast<size_t>(size.QuadPart), '\0');
    DWORD read = 0;
    const bool ok = ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()),
                             &read, nullptr) && read == bytes.size();
    CloseHandle(file);
    if (!ok) return false;
    *text = kiki::native::wide(bytes);
    return true;
}

std::wstring installedReleaseNotesPath(const AppState &state) {
    return kiki::native::joinPath(state.paths.updateDirectory,
                                  L"last-release-notes.txt");
}

namespace {

namespace tool_chrome = kiki::native::tool_chrome;

constexpr int kReleaseNotesBody = 7201;
constexpr int kReleaseNotesWidth = 640;
constexpr int kReleaseNotesHeight = 430;

void layoutReleaseNotes(HWND window) {
    RECT client{}; GetClientRect(window, &client);
    const auto px = [&](int value) { return tool_chrome::scaled(window, value); };
    constexpr int top = native::dialog_chrome::headerHeight + native::ui_style::space::medium;
    constexpr int bottom = native::dialog_chrome::footer + native::ui_style::space::section;
    const int pad = px(native::dialog_chrome::inset);
    const HWND body = GetDlgItem(window, kReleaseNotesBody);
    if (!body) return;
    MoveWindow(body, pad, px(top), std::max(1L, client.right - 2*pad),
               std::max(1L, client.bottom - px(top) - px(bottom)), TRUE);
    tool_chrome::roundChildWindow(body, 2 * native::ui_style::surface_style::actionCorner);
    native::dialog_chrome::layoutActions(window, {{IDOK, 130}});
}

struct ReleaseNotesContext {
    HWND owner = nullptr;
    std::wstring receiptPath;
    bool acknowledged = false;
    std::wstring heading;
    tool_chrome::ThemeBrushes brushes;
};

}  // namespace

LRESULT CALLBACK releaseNotesProcedure(HWND window, UINT message,
                                       WPARAM wParam, LPARAM lParam) {
    auto *context = reinterpret_cast<ReleaseNotesContext *>(
        GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto *creation = reinterpret_cast<const CREATESTRUCTW *>(lParam);
        context = reinterpret_cast<ReleaseNotesContext *>(
            creation->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(context));
        return TRUE;
    }
    if (!context) return DefWindowProcW(window, message, wParam, lParam);
    LRESULT result = 0;
    if (native::dialog_chrome::handleFrame(
            window, message, wParam, lParam, context->brushes,
            tool_chrome::HeaderButtons{0, 0, 0, IDOK}, &result)) {
        if (message == WM_DPICHANGED) layoutReleaseNotes(window);
        return result;
    }
    switch (message) {
        case WM_CREATE:
            tool_chrome::applyFrame(window, context->brushes.theme());
            return 0;
        case WM_SIZE:
            layoutReleaseNotes(window);
            return 0;
        case WM_PAINT:
            tool_chrome::paintBuffered(
                window, [window, context](HDC device, const RECT &client) {
                    const auto &theme = context->brushes.theme();
                    native::dialog_chrome::paintHeader(window, device, client, theme,
                        L"What's new in Kiki", context->heading, 0, native::dialog_chrome::Mark::Complete);
                    native::dialog_chrome::frameField(window, device, kReleaseNotesBody, theme);
                });
            return 0;
        case WM_COMMAND:
            if (LOWORD(wParam) == IDOK) {
                context->acknowledged = true;
                DestroyWindow(window);
                return 0;
            }
            break;
        case WM_CLOSE:
            /* The notes are dismissed by acknowledging them. */
            return 0;
        case WM_DESTROY:
            if (context->acknowledged)
                DeleteFileW(context->receiptPath.c_str());
            if (context->owner) {
                EnableWindow(context->owner, TRUE);
                SetForegroundWindow(context->owner);
            }
            SetWindowLongPtrW(window, GWLP_USERDATA, 0);
            delete context;
            return 0;
        default:
            break;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

void showPendingReleaseNotes(AppState *state) {
    const std::wstring path = installedReleaseNotesPath(*state);
    std::wstring receipt;
    if (!readSmallUtf8File(path, &receipt)) return;
    const size_t split = receipt.find(L'\n');
    const std::wstring version = split == std::wstring::npos
        ? versionText() : receipt.substr(0, split);
    std::wstring notes = split == std::wstring::npos
        ? receipt : receipt.substr(split + 1);
    if (notes.empty()) notes = L"This release includes maintenance and compatibility improvements.";
    notes = kiki::native::dialog_text::forMultilineEdit(notes);
    auto *context = new ReleaseNotesContext;
    context->owner = state->window;
    context->receiptPath = path;
    context->heading = L"Kiki " + version + L" is ready";
    context->brushes.updateDialog(state->workbench.launchpadPalette);
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    HWND notesWindow = tool_chrome::createOwnedWindow(
        instance, state->window, kReleaseNotesClass, L"What's new in Kiki",
        kReleaseNotesWidth, kReleaseNotesHeight, context,
        tool_chrome::OwnedWindowKind::Dialog);
    if (!notesWindow) {
        delete context;
        return;
    }
    tool_chrome::addChild(
        notesWindow, instance, L"EDIT", notes.c_str(),
        WS_TABSTOP | WS_VSCROLL | ES_LEFT | ES_MULTILINE | ES_AUTOVSCROLL |
            ES_READONLY,
        kReleaseNotesBody);
    HWND thanks = tool_chrome::addChild(notesWindow, instance, L"BUTTON",
                                        L"Got it",
                                        BS_DEFPUSHBUTTON | WS_TABSTOP, IDOK);
    native::dialog_chrome::watchButtons(notesWindow);
    layoutReleaseNotes(notesWindow);
    EnableWindow(state->window, FALSE);
    ShowWindow(notesWindow, SW_SHOW);
    SetFocus(thanks);
}

bool startPreparedUpdate(AppState *state) {
    if (state->preparedUpdateHelper.empty() ||
        state->preparedUpdateJournal.empty()) {
        return false;
    }
    // An edition's own update restarts only once every earlier step is done;
    // otherwise its checklist finishes it.
    if (kiki::edition_update::available() &&
        !kiki::edition_update::restartAllowed(
            {state->paths.dataRoot, state->paths.executable, findVpxExecutable(state), {}, {}})) {
        state->log.write(L"[edition-update] The restart waits for the update's remaining steps.");
        showUpdateChecklist(state);
        return false;
    }
    std::wstring error;
    if (!kiki::native::update::preparedUpdateApplies(
            state->preparedUpdateJournal, state->paths.executable, &error)) {
        state->log.write(L"Saved update is no longer applicable: " + error);
        state->preparedUpdateHelper.clear();
        state->preparedUpdateJournal.clear();
        closeUpdateProgress(state);
        beginUpdateWork(state, false, state->updateScope);
        return false;
    }
    /* closeMainWindow refuses while this work runs, which orphaned the
     * helper's five-minute wait and looped the "ready" offer. Stop here. */
    const wchar_t *busy =
        state->extractionRunning.load() ? L"a game installation"
        : kiki::native::stern_download_window::sternDownloadInProgress()
            ? L"a Stern download"
        : state->vpxSetupRunning.load() ? L"a VPX support installation"
        : state->tableScriptRunning ? L"a table inspection"
        : state->artworkRunning.load() ? L"an artwork download" : nullptr;
    if (busy) {
        setUpdateUi(state, UpdateUiState::Available,
                    L"The update stays downloaded. Finish or cancel " +
                        std::wstring(busy) + L" first, then choose Update Now.");
        kiki::native::notice::show(
            state->window,
            (L"Kiki must close to install the update, but " +
             std::wstring(busy) +
             L" is still running.\r\n\r\nFinish or cancel it, then choose "
             L"Update Now again. The update stays downloaded.")
                .c_str(),
            L"Finish the running work first", MB_OK | MB_ICONINFORMATION);
        return false;
    }
    setUpdateUi(state, UpdateUiState::Installing,
                L"The update is ready. Kiki is restarting to install it with rollback protection.");
    showUpdateProgress(
        state, {kiki::native::update_progress::Phase::Restarting, {}, 0, 0});
    kiki::native::update::recordPreparedUpdateAttempt(
        fs::path(state->preparedUpdateJournal).parent_path().wstring());
    if (!startUpdateHelper(state->preparedUpdateHelper,
                           state->preparedUpdateJournal,
                           GetCurrentProcessId(),
                           state->paths.applicationDirectory, &error)) {
        closeUpdateProgress(state);
        setUpdateUi(state, UpdateUiState::Available,
                    L"The update remains downloaded, but Kiki could not start the installer. " + error);
        kiki::native::notice::show(state->window, state->updateDetail.c_str(),
                    L"Could not restart Kiki", MB_OK | MB_ICONERROR);
        return false;
    }
    PostMessageW(state->window, WM_CLOSE, 0, 0);
    return true;
}

bool chooseUpdateChoice(HWND owner, UpdateChoice *choice) {
    auto *state = reinterpret_cast<AppState *>(GetWindowLongPtrW(owner, GWLP_USERDATA));
    if (!state) return false;
    const std::vector<kiki::native::choice::Item> choices{
        {1001, L"kiki-gadget", L"Update Gadget, then continue with its matched plugin/runtime package"},
        {1002, L"Get latest plugin",
         L"Download and install the newest matched Kiki plugin, runtime, graphics sidecars, decoder, and controller files"},
        {1004, L"Visual Pinball",
         L"Check the installed BGFX64 revision and install the newest offered build"},
    };
    const int selected = kiki::native::choice::show(
        owner, L"Check for updates", L"What would you like to update?",
        L"Choose Get latest plugin to install the current matched plugin and runtime package.\n\nGadget updates separately.\n\nChoose Visual Pinball to check for its latest available build.",
        choices, 1001,
        dialogTheme(state));
    if (selected == kiki::native::choice::kDismissed)
        return false;
    *choice = selected == 1001 ? UpdateChoice::Gadget :
              selected == 1002 ? UpdateChoice::VpxSupport :
                                 UpdateChoice::VisualPinball;
    return true;
}

}  // namespace kiki::gadget_app
