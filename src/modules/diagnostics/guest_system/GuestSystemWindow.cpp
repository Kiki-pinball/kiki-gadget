#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "GuestSystemWindowDetail.h"
#include "platform/windows/ApplicationIcon.h"
#include "platform/windows/WindowRedrawBatch.h"

#include "modules/workspace/presentation/WorkspaceWindowTitle.h"

#include <commctrl.h>

namespace kiki::native::guest_system {

Window::Impl::~Impl() {
    if (window) DestroyWindow(window);
    if (fixedFont) DeleteObject(fixedFont);
}

std::wstring Window::Impl::palette() const {
    return settings ? settings->launchpadPalette : L"purple";
}

void Window::Impl::applyTheme() {
    if (!window || !brushes.update(palette())) return;
    tool_chrome::applyFrame(window, brushes.theme());
    tool_chrome::applyListTheme(GetDlgItem(window, IdProcesses),
                                brushes.theme());
    tool_chrome::applyListTheme(GetDlgItem(window, IdRegions),
                                brushes.theme());
    RedrawWindow(window, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW |
                     RDW_NOERASE);
}

void Window::Impl::togglePinned() {
    if (!window) return;
    pinPreferenceExplicit = true;
    tool_chrome::setPinned(window, !tool_chrome::pinned(window));
    InvalidateRect(GetDlgItem(window, IdPin), nullptr, FALSE);
    savePlacement();
}

LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM wParam,
                           LPARAM lParam) {
    auto *state = reinterpret_cast<Window::Impl *>(
        GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto *create = reinterpret_cast<const CREATESTRUCTW *>(lParam);
        state = reinterpret_cast<Window::Impl *>(create->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
        state->window = window;
        return TRUE;
    }
    if (!state) return DefWindowProcW(window, message, wParam, lParam);
    switch (message) {
        case WM_CREATE: {
            state->brushes.update(state->palette());
            tool_chrome::applyFrame(window, state->brushes.theme());
            tool_chrome::addAlwaysOnTopMenuItem(window);
            state->createControls();
            state->layout();
            SetTimer(window, kRefreshTimer, kRefreshMilliseconds, nullptr);
            return 0;
        }
        case WM_NCCALCSIZE:
            if (wParam) return 0;
            break;
        case WM_NCHITTEST:
            return tool_chrome::hitTest(
                window, lParam, kHeaderControls.data(), kHeaderControls.size());
        case WM_GETMINMAXINFO: {
            auto *limits = reinterpret_cast<MINMAXINFO *>(lParam);
            limits->ptMinTrackSize.x = tool_chrome::scaled(
                window, kPlacementDefaults.minimumWidth);
            limits->ptMinTrackSize.y = tool_chrome::scaled(
                window, kPlacementDefaults.minimumHeight);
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
            state->layout();
            return 0;
        }
        case WM_PAINT:
            tool_chrome::paintBuffered(
                window, [state](HDC device, const RECT &client) {
                    tool_chrome::paintHeader(
                        state->window, device, client, state->brushes.theme(),
                        workspace_title::shortTitle(
                            workspace_title::Role::GuestSystem).data(),
                        108);
                });
            return 0;
        case WM_DRAWITEM:
            tool_chrome::drawStandardButton(
                reinterpret_cast<const DRAWITEMSTRUCT *>(lParam),
                state->brushes.theme(), IdPin, IdClose);
            return TRUE;
        case WM_TIMER:
            if (wParam == kRefreshTimer && IsWindowVisible(window)) state->refreshData();
            return 0;
        case WM_COMMAND:
            switch (LOWORD(wParam)) {
                case IdPin: state->togglePinned(); return 0;
                case IdClose: PostMessageW(window, WM_CLOSE, 0, 0); return 0;
                case IdRefresh: state->refreshData(true); return 0;
                case IdRead: state->readSelection(); return 0;
                case IdApply: state->applyEdit(); return 0;
                case IdUndo: state->undoLastEdit(); return 0;
            }
            break;
        case WM_NOTIFY: {
            const auto *notice = reinterpret_cast<const NMHDR *>(lParam);
            if (notice->idFrom == IdRegions &&
                (notice->code == LVN_ITEMCHANGED || notice->code == NM_DBLCLK)) {
                if (state->updatingLists) return 0;
                const int selected = ListView_GetNextItem(
                    GetDlgItem(window, IdRegions), -1, LVNI_SELECTED);
                state->selectRegion(selected);
                if (notice->code == NM_DBLCLK && selected >= 0) state->readSelection();
                return 0;
            }
            break;
        }
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX:
            return tool_chrome::colorChild(
                message, wParam, lParam, state->brushes.theme(),
                state->brushes.background(), state->brushes.panel());
        case WM_ERASEBKGND: return 1;
        case WM_SYSCOMMAND:
            if ((wParam & 0xFFF0) == tool_chrome::kAlwaysOnTopCommand) {
                state->togglePinned();
                return 0;
            }
            break;
        case WM_CLOSE:
            state->savePlacement();
            ShowWindow(window, SW_HIDE);
            return 0;
        case WM_DESTROY:
            KillTimer(window, kRefreshTimer);
            state->window = nullptr;
            return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

Window::Window() : impl_(std::make_unique<Impl>()) {}
Window::~Window() = default;

bool Window::initialize(HINSTANCE instance, advanced_session::Session *session,
                        const PortablePaths *paths,
                        workbench::Settings *settings,
                        std::wstring *error) {
    if (!instance || !session || !paths) {
        if (error) *error = L"Guest System window initialization is incomplete.";
        return false;
    }
    impl_->instance = instance;
    impl_->session = session;
    impl_->paths = paths;
    impl_->settings = settings;
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.style = CS_HREDRAW | CS_VREDRAW;
    windowClass.lpfnWndProc = procedure;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.hIcon = kiki::native::applicationIcon(instance);
    windowClass.lpszClassName = kClassName;
    if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        if (error) *error = L"Windows could not register the Guest System window.";
        return false;
    }
    if (error) error->clear();
    return true;
}

void Window::show() {
    if (!impl_->window) {
        const std::wstring title = workspace_title::taskbarTitle(
            workspace_title::Role::GuestSystem, {});
        impl_->window = tool_chrome::createTopLevelWindow(
            impl_->instance, kClassName, title.c_str(), 1120, 820,
            impl_.get(), false);
        if (!impl_->window) return;
        tool_placement::apply(impl_->window, *impl_->paths, kPlacementScope,
                              kPlacementKey, kPlacementDefaults, false,
                              &impl_->pinPreferenceExplicit);
        tool_chrome::syncAlwaysOnTopMenuItem(impl_->window);
    }
    if (!impl_->window) return;
    impl_->applyTheme();
    if (!IsWindowVisible(impl_->window) && impl_->session)
        impl_->session->invalidateDiagnostic(remote::DiagnosticView::Guest);
    impl_->refreshData(true);
    ShowWindow(impl_->window,
               IsIconic(impl_->window) ? SW_RESTORE : SW_SHOW);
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
        impl_->applyTheme();
        impl_->refreshData();
    }
}

void Window::close() {
    if (impl_->window) {
        impl_->savePlacement();
        ShowWindow(impl_->window, SW_HIDE);
    }
}

void Window::Impl::savePlacement() const {
    if (window && paths)
        tool_placement::save(window, *paths, kPlacementScope, kPlacementKey,
                             pinPreferenceExplicit);
}

}  // namespace kiki::native::guest_system
