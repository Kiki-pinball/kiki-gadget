#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "InsiderConnectedWindowDetail.h"
#include "platform/windows/ApplicationIcon.h"
#include "platform/windows/WindowRedrawBatch.h"

#include "modules/workspace/presentation/WorkspaceWindowTitle.h"

#include <commctrl.h>

namespace kiki::native::insider_connected {

LRESULT CALLBACK windowProcedure(HWND window, UINT message, WPARAM wParam,
                                 LPARAM lParam) {
    auto *state = reinterpret_cast<Monitor::Impl *>(
        GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto *create = reinterpret_cast<const CREATESTRUCTW *>(lParam);
        state = reinterpret_cast<Monitor::Impl *>(create->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(state));
        state->window = window;
        return TRUE;
    }
    if (!state) return DefWindowProcW(window, message, wParam, lParam);
    switch (message) {
        case WM_CREATE:
            state->brushes.update(state->palette());
            tool_chrome::applyFrame(window, state->brushes.theme());
            tool_chrome::addAlwaysOnTopMenuItem(window);
            state->createControls();
            state->layout();
            SetTimer(window, kRefreshTimer, kRefreshMilliseconds, nullptr);
            return 0;
        case WM_NCCALCSIZE:
            /* The painted header owns the caption area; WS_CAPTION stays
             * for taskbar and accessibility identity. */
            if (wParam) return 0;
            break;
        case WM_NCHITTEST:
            return tool_chrome::hitTest(window, lParam, kHeaderControls.data(),
                                        kHeaderControls.size());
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
            state->layout();
            return 0;
        }
        case WM_PAINT:
            tool_chrome::paintBuffered(
                window, [state](HDC device, const RECT &client) {
                    tool_chrome::paintHeader(
                        state->window, device, client, state->brushes.theme(),
                        L"Monitor \"Network\"",
                        108);
                });
            return 0;
        case WM_DRAWITEM:
            tool_chrome::drawStandardButton(
                reinterpret_cast<const DRAWITEMSTRUCT *>(lParam),
                state->brushes.theme(), IdPin, IdClose);
            return TRUE;
        case WM_ERASEBKGND: return 1;
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX:
            return tool_chrome::colorChild(
                message, wParam, lParam, state->brushes.theme(),
                state->brushes.background(), state->brushes.panel());
        case WM_TIMER:
            if (wParam == kRefreshTimer && IsWindowVisible(window))
                state->refreshData();
            return 0;
        case WM_COMMAND:
            switch (LOWORD(wParam)) {
                case IdPin: state->togglePinned(); return 0;
                case IdClose: PostMessageW(window, WM_CLOSE, 0, 0); return 0;
                case IdRefresh: state->refreshData(true); return 0;
                case IdClear: state->clearView(); return 0;
                case IdExport: state->exportCapture(); return 0;
            }
            break;
        case WM_NOTIFY: {
            const auto *notice = reinterpret_cast<const NMHDR *>(lParam);
            if (notice->idFrom == IdEvents && notice->code == LVN_ITEMCHANGED) {
                const int selected = ListView_GetNextItem(
                    GetDlgItem(window, IdEvents), -1, LVNI_SELECTED);
                state->showDetail(selected);
                return 0;
            }
            break;
        }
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

Monitor::Monitor() : impl_(std::make_unique<Impl>()) {}
Monitor::~Monitor() = default;

bool Monitor::initialize(HINSTANCE instance,
                        advanced_session::Session *session,
                        const PortablePaths *paths,
                        workbench::Settings *settings,
                        std::wstring *error) {
    if (!instance || !session || !paths) {
        if (error)
            *error = L"Insider Connected window initialization is incomplete.";
        return false;
    }
    impl_->instance = instance;
    impl_->session = session;
    impl_->paths = paths;
    impl_->settings = settings;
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
            *error = L"Windows could not register the Insider Connected window.";
        return false;
    }
    if (error) error->clear();
    return true;
}

void Monitor::show() {
    impl_->showMonitor();
}

void Monitor::Impl::showMonitor() {
    if (!window) {
        const std::wstring title = L"Monitor \"Network\"";
        const bool pinInitially = pinByDefault();
        window = tool_chrome::createTopLevelWindow(
            instance, kWindowClassName, title.c_str(), 800, 520, this,
            pinInitially);
        if (!window) return;
        tool_placement::apply(window, *paths, kPlacementScope,
                              kPlacementKey, kPlacementDefaults, pinInitially,
                              &pinPreferenceExplicit);
        tool_chrome::syncAlwaysOnTopMenuItem(window);
    }
    applyTheme();
    if (!IsWindowVisible(window) && session)
        session->invalidateDiagnostic(remote::DiagnosticView::Insider);
    refreshData(true);
    ShowWindow(window, IsIconic(window) ? SW_RESTORE : SW_SHOW);
    /* The parent is explicitly double-buffered; repaint after showing so the
     * complete monitor and its children are present immediately. */
    RedrawWindow(window, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN |
                     RDW_UPDATENOW);
    SetForegroundWindow(window);
}

bool Monitor::visible() const {
    return (impl_->window && IsWindowVisible(impl_->window));
}

bool Monitor::inFront(HWND foregroundWindow) const {
    return foregroundWindow &&
           (foregroundWindow == impl_->window);
}

void Monitor::refresh() {
    if (impl_->window && IsWindowVisible(impl_->window)) impl_->refreshData();
}

void Monitor::close() {
    if (impl_->window && IsWindowVisible(impl_->window)) {
        impl_->savePlacement();
        ShowWindow(impl_->window, SW_HIDE);
    }
}

}  // namespace kiki::native::insider_connected
