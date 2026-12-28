#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "IcPlayerWindowDetail.h"
#include "modules/launchpad/artwork/InsiderArtworkButton.h"
#include "platform/windows/ApplicationIcon.h"
#include "modules/workspace/shell/DialogChrome.h"
#include "platform/windows/WindowRedrawBatch.h"
#include "platform/windows/style/SpecialtyColors.h"
#include "platform/windows/dialogs/Notice.h"

#include "modules/workspace/presentation/WorkspaceWindowTitle.h"

#include <commdlg.h>


namespace kiki::native::ic_player_window {

LRESULT CALLBACK windowProcedure(HWND window, UINT message, WPARAM wParam,
                                 LPARAM lParam) {
    auto *state = reinterpret_cast<Window::Impl *>(
        GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto *create = reinterpret_cast<const CREATESTRUCTW *>(lParam);
        state = reinterpret_cast<Window::Impl *>(create->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(state));
        state->window = window;
        return TRUE;
    }
    if (!state) return DefWindowProcW(window, message, wParam, lParam);
    switch (message) {
        case WM_CREATE:
            state->brushes.updateDialog(state->palette());
            tool_chrome::applyFrame(window, state->brushes.theme());
            tool_chrome::addAlwaysOnTopMenuItem(window);
            state->createControls();
            state->loadStore();
            state->loadRuntimeOptions();
            return 0;
        case WM_NCCALCSIZE:
            /* The painted header owns the caption area; WS_CAPTION stays
             * for taskbar and accessibility identity. */
            if (wParam) return 0;
            break;
        case WM_NCHITTEST:
            return tool_chrome::hitTest(window, lParam, kHeaderControls.data(),
                                        kHeaderControls.size(), {true, dialog_chrome::headerHeight});
        case WM_GETMINMAXINFO: {
            auto *limits = reinterpret_cast<MINMAXINFO *>(lParam);
            limits->ptMinTrackSize.x =
                tool_chrome::scaled(window, kPlacementDefaults.minimumWidth);
            limits->ptMinTrackSize.y =
                tool_chrome::scaled(window, kPlacementDefaults.minimumHeight);
            return 0;
        }
        case WM_SIZE:
            layoutWindowChildren(window, [&] { state->layout(); });
            return 0;
        case WM_DPICHANGED: {
            const auto *suggested = reinterpret_cast<const RECT *>(lParam);
            SetWindowPos(window, nullptr, suggested->left, suggested->top,
                         suggested->right - suggested->left,
                         suggested->bottom - suggested->top,
                         SWP_NOACTIVATE | SWP_NOZORDER);
            tool_chrome::refreshChildFonts(window);
            state->createFixedFont();
            tool_chrome::applyComboTheme(GetDlgItem(window, IdAvatar),
                                         state->brushes.theme());
            SendMessageW(GetDlgItem(window, IdPlayers), LB_SETITEMHEIGHT, 0,
                         tool_chrome::scaled(window, kPlayerRowHeight));
            state->layout();
            return 0;
        }
        case WM_PAINT:
            tool_chrome::paintBuffered(
                window, [state](HDC device, const RECT &client) {
                    const auto &theme = state->brushes.theme();
                    const bool editor = state->addingPlayer || state->editingPlayer;
                    const auto title = state->addingPlayer ? L"New player" : state->editingPlayer
                        ? L"Edit player" : workspace_title::shortTitle(workspace_title::Role::InsiderConnected).data();
                    dialog_chrome::paintHeader(state->window, device, client, theme, title,
                        editor ? L"Choose the name and avatar shown in games."
                               : L"Player profiles and progress stay on this computer.", 2);
                    if (!editor && !state->store.players().empty())
                        dialog_chrome::frameField(state->window, device, IdPlayers, theme);
                });
            return 0;
        case WM_DRAWITEM: {
            const auto *item = reinterpret_cast<const DRAWITEMSTRUCT *>(lParam);
            if (item->CtlType == ODT_COMBOBOX)
                tool_chrome::drawComboItem(item, state->brushes.theme());
            else if (item->CtlID == IdDownloadAvatars)
                insider_artwork::drawDownload(*item, state->brushes.theme(), state->brushes.theme().background,
                    state->gallery.complete(), state->gallery.installed != 0);
            else if (item->CtlID == IdPlayers)
                state->drawPlayerRow(item);
            else if (item->CtlID == IdPreview)
                state->drawPreview(item);
            else if (item->CtlID == IdLoginHeading)
                dialog_chrome::heading(*item, state->brushes.theme());
            else if (item->CtlID == IdEmpty) {
                const auto c = dialog_chrome::colors(state->brushes.theme());
                const auto dpi = dpi_scaling::forWindow(window);
                if (!ui_style::drawControl(item->hDC, item->rcItem, dpi, c.bottom, [&](auto &s, float w, float h) {
                    s.box(0, 0, w, h, c.well, ui_style::surface_style::actionCorner);
                    const float center = h/2 + (h >= 144 ? 25 : 0);
                    if (h >= 144) ui_style::setup::tile(s, dialog_chrome::Mark::Pinball, w/2, center - 54, c, 42);
                    s.text(w/2, center - 13, L"No local players", ui_style::surface_style::item,
                           c.text, true, DWRITE_TEXT_ALIGNMENT_CENTER, w - 24);
                    s.text(w/2, center + 14, L"Choose New player to create a profile.",
                           ui_style::font::detailPixels, c.muted, false, DWRITE_TEXT_ALIGNMENT_CENTER, w - 24);
                })) ui_style::drawLabel(item->hDC, item->rcItem, dpi, L"No local players. Choose New player to start.",
                                         c.well, c.text, ui_style::font::detailPixels, false, DWRITE_TEXT_ALIGNMENT_CENTER);
            } else {
                const int primary = state->addingPlayer || state->editingPlayer ? IdSave :
                                    state->store.players().empty() ? IdNew : IdLogIn;
                dialog_chrome::drawButton(item, state->brushes.theme(), {IdPin, IdClose, 0, primary});
            }
            return TRUE;
        }
        case WM_ERASEBKGND: return 1;
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
            if (message == WM_CTLCOLORSTATIC) {
                const int id = GetDlgCtrlID(reinterpret_cast<HWND>(lParam));
                if (id == IdRuntimeOverrideWarning || id == IdActivePlayerHint || id == IdIdentitySafetyNotice ||
                    id == IdAvatarLabel || id == IdColorLabel || id == IdHotkeyLabel || id == IdScannerLabel ||
                    (id >= IdFirstField && (id - IdFirstField) % 2 == 0)) {
                    SetTextColor(reinterpret_cast<HDC>(wParam), id == IdRuntimeOverrideWarning
                                 ? ui_style::color::warning : state->brushes.theme().muted);
                    SetBkMode(reinterpret_cast<HDC>(wParam), TRANSPARENT);
                    return reinterpret_cast<LRESULT>(state->brushes.background());
                }
            }
            return tool_chrome::colorChild(
                message, wParam, lParam, state->brushes.theme(),
                state->brushes.background(), state->brushes.panel());
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX:
            return tool_chrome::colorChild(
                message, wParam, lParam, state->brushes.theme(),
                state->brushes.background(), state->brushes.panel());
        case WM_COMMAND:
            if (LOWORD(wParam) == IdPlayers &&
                (HIWORD(wParam) == LBN_SELCHANGE ||
                 HIWORD(wParam) == LBN_DBLCLK)) {
                state->selectPlayer(static_cast<int>(SendMessageW(
                    GetDlgItem(window, IdPlayers), LB_GETCURSEL, 0, 0)));
                if (HIWORD(wParam) == LBN_DBLCLK) state->beginEditPlayer();
                return 0;
            }
            if (LOWORD(wParam) == IdAvatar && HIWORD(wParam) == CBN_SELCHANGE) {
                state->avatarChanged();
                return 0;
            }
            if (LOWORD(wParam) == IdScanner &&
                HIWORD(wParam) == EN_KILLFOCUS) {
                state->applyScannerPort();
                return 0;
            }
            switch (LOWORD(wParam)) {
                case IdDownloadAvatars:
                    if (HIWORD(wParam) == BN_CLICKED && state->downloadAvatars)
                        state->downloadAvatars(window, [state]() { state->refreshGallery(); });
                    return 0;
                case IdPin: state->togglePinned(); return 0;
                case IdClose: PostMessageW(window, WM_CLOSE, 0, 0); return 0;
                case IdNew: state->beginNewPlayer(); return 0;
                case IdRecover: state->beginRecovery(); return 0;
                case IdEdit: state->beginEditPlayer(); return 0;
                case IdRemove: state->removePlayer(); return 0;
                case IdOpenPlayerFile: state->openPlayerFile(); return 0;
                case IdOpenGameData: state->openGameData(); return 0;
                case IdSave: state->save(); return 0;
                case IdCancel: state->cancelEditor(); return 0;
                case IdRegenerate: state->regenerateIdentity(); return 0;
                case IdActivate:
                case IdLogIn: state->setStatus(state->usePlayer(LOWORD(wParam) == IdLogIn)); return 0;
                case IdMonitor:
                    if (state->showNetworkMonitor)
                        state->showNetworkMonitor();
                    return 0;
                case IdIcOnline:
                    if (HIWORD(wParam) == BN_CLICKED)
                        state->saveRuntimeOption();
                    return 0;
                case IdColor: state->chooseColor(); return 0;
            }
            break;
        case WM_TIMER:
            if (wParam == Window::Impl::recoveryTimer) { state->finishRecovery(); return 0; }
            break;
        case WM_SYSCOMMAND:
            if ((wParam & 0xFFF0) == tool_chrome::kAlwaysOnTopCommand) {
                state->togglePinned();
                return 0;
            }
            break;
        case WM_CLOSE:
            state->cancelRecovery();
            state->cancelEditor();
            state->savePlacement();
            ShowWindow(window, SW_HIDE);
            return 0;
        case WM_DESTROY: state->window = nullptr; return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

Window::Window() : impl_(std::make_unique<Impl>()) {}
Window::~Window() = default;

void Window::setAvatarDownload(AvatarDownload download) {
    impl_->downloadAvatars = std::move(download);
}

bool Window::initialize(HINSTANCE instance,
                        advanced_session::Session *session,
                        const PortablePaths *paths,
                        workbench::Settings *settings,
                        LaunchSettings *launchSettings,
                        const std::wstring *selectedGameStatePath,
                        const std::wstring *selectedGameProfileId,
                        std::function<void()> showNetworkMonitor,
                        std::wstring *error) {
    if (!instance || !session || !paths) {
        if (error) *error = L"IC player window initialization is incomplete.";
        return false;
    }
    impl_->instance = instance;
    impl_->session = session;
    impl_->paths = paths;
    impl_->settings = settings;
    impl_->launchSettings = launchSettings;
    impl_->selectedGameStatePath = selectedGameStatePath;
    impl_->selectedGameProfileId = selectedGameProfileId;
    impl_->showNetworkMonitor = std::move(showNetworkMonitor);
    if (!impl_->gdiplusToken) {
        Gdiplus::GdiplusStartupInput input;
        if (Gdiplus::GdiplusStartup(&impl_->gdiplusToken, &input, nullptr) !=
            Gdiplus::Ok)
            impl_->gdiplusToken = 0;
    }
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = windowProcedure;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.hIcon = kiki::native::applicationIcon(instance);
    windowClass.lpszClassName = kWindowClassName;
    if (!RegisterClassExW(&windowClass) &&
        GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        if (error)
            *error = L"Windows could not register the IC player window.";
        return false;
    }
    if (error) error->clear();
    return true;
}

void Window::show() {
    const bool reopening = impl_->window && !IsWindowVisible(impl_->window);
    if (!impl_->window) {
        const std::wstring title = workspace_title::taskbarTitle(
            workspace_title::Role::InsiderConnected, {});
        const bool pinByDefault = impl_->pinByDefault();
        impl_->window = tool_chrome::createTopLevelWindow(
            impl_->instance, kWindowClassName, title.c_str(), 800, 520,
            impl_.get(), pinByDefault);
        if (!impl_->window) return;
        tool_placement::apply(impl_->window, *impl_->paths, kPlacementScope,
                              kPlacementKey, kPlacementDefaults, pinByDefault,
                              &impl_->pinPreferenceExplicit);
        tool_chrome::syncAlwaysOnTopMenuItem(impl_->window);
    }
    if (reopening) {
        impl_->refreshGallery();
        impl_->loadStore();
    }
    impl_->loadRuntimeOptions();
    impl_->applyTheme();
    ShowWindow(impl_->window, IsIconic(impl_->window) ? SW_RESTORE : SW_SHOW);
    /* The parent already paints through paintBuffered. Repaint it and its
     * children after showing so a previously obscured window is complete. */
    RedrawWindow(impl_->window, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN |
                     RDW_UPDATENOW);
    SetForegroundWindow(impl_->window);
}

bool Window::visible() const {
    return impl_->window && IsWindowVisible(impl_->window);
}

bool Window::inFront(HWND foregroundWindow) const {
    return foregroundWindow && foregroundWindow == impl_->window;
}

void Window::refresh() {
    if (impl_->window && IsWindowVisible(impl_->window)) {
        impl_->loadRuntimeOptions();
        impl_->applyTheme();
    }
}

void Window::close() {
    impl_->cancelRecovery();
    if (impl_->window && IsWindowVisible(impl_->window)) {
        impl_->cancelEditor();
        impl_->savePlacement();
        ShowWindow(impl_->window, SW_HIDE);
    }
}

}  // namespace kiki::native::ic_player_window
