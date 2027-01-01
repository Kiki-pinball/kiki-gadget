#include "KikiGadgetOperations.h"
#include "EditionUpdate.h"
#include "core/ProductEdition.h"
#include "modules/updates/release_notes/ReleaseDescriptions.h"
#include "modules/updates/release_notes/ReleaseNotesModel.h"
#include "platform/windows/BrowserView.h"
#include <cstdio>
#include "UpdatePreviewWindow.h"
#include "platform/windows/style/Style.h"
#include "platform/windows/dialogs/DialogText.h"
#include "modules/game_import/game_download_window/GameDownloadWindow.h"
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
constexpr int kReleaseNotesWidth = 700;
constexpr int kReleaseNotesHeight = 560;

std::string noteResource(unsigned id) {
    const HMODULE app = GetModuleHandleW(nullptr);
    const auto resource = FindResourceW(app, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10));
    if (!resource) return {};
    const auto loaded = LoadResource(app, resource);
    const auto size = SizeofResource(app, resource);
    const auto *bytes = loaded ? static_cast<const char *>(LockResource(loaded)) : nullptr;
    return bytes && size ? std::string(bytes, size) : std::string{};
}

std::string notePalette(const native::tool_theme::Theme &theme) {
    const auto color = [](COLORREF value) {
        char out[8]{};
        std::snprintf(out,sizeof(out),"#%02x%02x%02x",GetRValue(value),GetGValue(value),GetBValue(value));
        return std::string(out);
    };
    return "--panel:" + color(theme.panel) + ";--well:" + color(theme.well) +
        ";--text:" + color(theme.text) + ";--muted:" + color(theme.muted) +
        ";--edge:" + color(theme.edge) + ";--accent:" + color(theme.accent) + ";";
}

std::wstring releaseMarker(const AppState &state) {
    return native::joinPath(state.paths.updateDirectory,
        native::release_notes::markerName(product::edition.wideApplication, versionText()));
}

bool rememberRelease(AppState &state, const std::wstring &path) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                              CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    else if (GetLastError() != ERROR_FILE_EXISTS) {
        state.log.write(L"[release-notes] Could not remember this version.");
        return false;
    }
    return true;
}

struct ReleaseNotesContext {
    AppState *app = nullptr;
    std::wstring receiptPath, receipt, markerPath, heading;
    bool acknowledged = false;
    tool_chrome::ThemeBrushes brushes;
    native::browser_view::View browser;

    void remember() const {
        if (!rememberRelease(*app, markerPath)) return;
        std::wstring current;
        if (!receipt.empty() && readSmallUtf8File(receiptPath, &current) && current == receipt)
            DeleteFileW(receiptPath.c_str());
    }
};

void layoutReleaseNotes(HWND window, ReleaseNotesContext *context) {
    RECT client{}; GetClientRect(window, &client);
    const auto px = [&](int value) { return tool_chrome::scaled(window, value); };
    constexpr int top = native::dialog_chrome::headerHeight + native::ui_style::space::medium;
    constexpr int bottom = native::dialog_chrome::footer + native::ui_style::space::section;
    const int pad = px(native::dialog_chrome::inset);
    const HWND body = GetDlgItem(window, kReleaseNotesBody);
    if (!body) return;
    const int width = std::max(1L, client.right - 2*pad);
    const int height = std::max(1L, client.bottom - px(top) - px(bottom));
    MoveWindow(body, pad, px(top), width, height, TRUE);
    context->browser.resize({pad, px(top), pad+width, px(top)+height}, GetDpiForWindow(window));
    tool_chrome::roundChildWindow(body, 2 * native::ui_style::surface_style::actionCorner);
    native::dialog_chrome::layoutActions(window, {{IDOK, 130}});
}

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
        if (message == WM_DPICHANGED) layoutReleaseNotes(window, context);
        return result;
    }
    switch (message) {
        case WM_CREATE:
            tool_chrome::applyFrame(window, context->brushes.theme());
            return 0;
        case WM_MOVE:
            context->browser.moved();
            break;
        case WM_SIZE:
            layoutReleaseNotes(window, context);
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
            if (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL) {
                context->acknowledged = true;
                DestroyWindow(window);
                return 0;
            }
            break;
        case WM_CLOSE:
            context->acknowledged = true;
            DestroyWindow(window);
            return 0;
        case WM_DESTROY:
            context->browser.close();
            if (context->acknowledged) context->remember();
            if (IsWindow(context->app->window)) {
                EnableWindow(context->app->window, TRUE);
                SetForegroundWindow(context->app->window);
            }
            SetWindowLongPtrW(window, GWLP_USERDATA, 0);
            delete context;
            return 0;
        default:
            break;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

void rememberInitialRelease(AppState &state, bool hadSettings) {
    // Set the existing per-version marker before setup can post a ready event.
    // Leave update receipts and explicitly requested notes alone.
    if (native::release_notes::initialInstall(hadSettings, state.setupSelections.vpxWasSelected(),
                                              native::regularFile(installedReleaseNotesPath(state))))
        rememberRelease(state, releaseMarker(state));
}

void showReleaseNotes(AppState *state, bool requested) {
    if (!state || state->closeDeadline || state->startupLoading || state->mainWindowIsInTray ||
        !IsWindowEnabled(state->window) || !IsWindowVisible(state->window) || IsIconic(state->window)) return;
    const auto version = versionText();
    const auto marker = releaseMarker(*state);
    const bool starting = state->startupAutoStart || !state->startupReplayLog.empty() ||
        state->guidedSetupActive || state->romStart.busy() || state->runtime->running() ||
        state->managedVpxProcess || state->vpxLoading || state->vpxLaunchPreparation.busy() ||
        state->pendingLaunchRecord;
    if (!native::release_notes::shouldShow(requested, native::regularFile(marker),
                                           state->setupReady(), starting)) return;

    const auto path = installedReleaseNotesPath(*state);
    std::wstring receipt;
    readSmallUtf8File(path, &receipt);
    native::release_descriptions::Description local;
    std::wstring fallback = L"This release includes maintenance and compatibility improvements.";
    if (native::release_descriptions::loadEmbedded(
            native::release_descriptions::Component::Gadget, &local, nullptr))
        fallback = native::release_descriptions::formatForPrompt(local, version);
    const auto content = native::release_notes::select(version, native::wide(noteResource(9203)),
        native::wide(noteResource(9204)), receipt, fallback);

    auto *context = new ReleaseNotesContext;
    context->app = state;
    context->markerPath = marker;
    context->receiptPath = path;
    if (content.matchingReceipt) context->receipt = std::move(receipt);
    context->heading = std::wstring(kProductName) + L" " + version + L" is ready";
    context->brushes.updateDialog(state->workbench.launchpadPalette);
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    int width = kReleaseNotesWidth, height = kReleaseNotesHeight;
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    if (GetMonitorInfoW(MonitorFromWindow(state->window, MONITOR_DEFAULTTONEAREST), &monitor)) {
        const auto dpi = native::dpi_scaling::forWindow(state->window);
        const RECT &area = monitor.rcWork;
        width = std::min(width, native::dpi_scaling::logical(dpi, area.right-area.left));
        height = std::min(height, native::dpi_scaling::logical(dpi, area.bottom-area.top));
    }
    HWND notesWindow = tool_chrome::createOwnedWindow(
        instance, state->window, kReleaseNotesClass, L"What's new in Kiki",
        width, height, context,
        tool_chrome::OwnedWindowKind::Dialog);
    if (!notesWindow) {
        delete context;
        return;
    }
    // Native text remains readable during startup and if WebView2 is absent.
    const auto notes = native::dialog_text::forMultilineEdit(content.text);
    HWND body = tool_chrome::addChild(
        notesWindow, instance, L"EDIT", notes.c_str(),
        WS_TABSTOP | WS_VSCROLL | ES_LEFT | ES_MULTILINE | ES_AUTOVSCROLL |
            ES_READONLY,
        kReleaseNotesBody);
    HWND thanks = tool_chrome::addChild(notesWindow, instance, L"BUTTON",
                                        L"Got it", BS_DEFPUSHBUTTON | WS_TABSTOP, IDOK);
    if (!thanks || !body) {
        DestroyWindow(notesWindow);
        return;
    }
    native::dialog_chrome::watchButtons(notesWindow);
    layoutReleaseNotes(notesWindow, context);
    EnableWindow(state->window, FALSE);
    ShowWindow(notesWindow, SW_SHOW);
    SetFocus(thanks);
    state->log.write(L"[release-notes] Showing " + version);
    const auto page = native::release_notes::document(noteResource(9202), native::utf8(content.text),
                                                       notePalette(context->brushes.theme()));
    if (page.empty()) return;
    context->browser.openDocument(notesWindow, state->paths.dataRoot, native::wide(page),
        [context, body](const std::wstring &status) {
            if (!status.empty()) context->browser.visible(false);
            ShowWindow(body, status.empty() ? SW_HIDE : SW_SHOW);
            if (status.empty()) {
                context->browser.visible(true);
                context->app->log.write(L"[release-notes] Markdown document ready.");
            }
        });
    layoutReleaseNotes(notesWindow, context);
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
        : kiki::native::game_download_window::sternDownloadInProgress()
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
        {1005, L"What's new in " + std::wstring(kProductName) + L" " + versionText(), L"Read the release notes for this installed version"},
        {1004, L"Visual Pinball",
         L"Check the installed BGFX64 revision and install the newest offered build"},
    };
    const int selected = kiki::native::choice::show(
        owner, L"Check for updates", L"What would you like to update?",
        L"Choose Get latest plugin to install the current matched plugin and runtime package.\n\nGadget updates separately.\n\nChoose Visual Pinball to check for its latest available build. Open What's new to read the installed notes.",
        choices, 1001,
        dialogTheme(state));
    if (selected == kiki::native::choice::kDismissed)
        return false;
    *choice = selected == 1001 ? UpdateChoice::Gadget :
              selected == 1002 ? UpdateChoice::VpxSupport :
              selected == 1005 ? UpdateChoice::ReleaseNotes :
                                 UpdateChoice::VisualPinball;
    return true;
}

}  // namespace kiki::gadget_app
