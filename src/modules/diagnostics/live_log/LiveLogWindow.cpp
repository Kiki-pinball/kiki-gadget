#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "LiveLogWindowDetail.h"
#include "platform/windows/ApplicationIcon.h"
#include "platform/windows/WindowRedrawBatch.h"

#include "modules/workspace/presentation/WorkspaceWindowTitle.h"

namespace kiki::native::live_log {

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
        case WM_CREATE: {
            state->brushes.update(state->palette());
            tool_chrome::applyFrame(window, state->brushes.theme());
            tool_chrome::addAlwaysOnTopMenuItem(window);
            state->createControls();
            state->layout();
            SetTimer(window, kRefreshTimer, 750, nullptr);
            state->poll();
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
                            workspace_title::Role::LiveLog).data(),
                        108);
                });
            return 0;
        case WM_DRAWITEM:
            tool_chrome::drawStandardButton(
                reinterpret_cast<const DRAWITEMSTRUCT *>(lParam),
                state->brushes.theme(), IdPin, IdClose);
            return TRUE;
        case WM_TIMER:
            if (wParam == kRefreshTimer && IsWindowVisible(window))
                state->poll();
            return 0;
        case WM_COMMAND:
            switch (LOWORD(wParam)) {
                case IdChoose: state->choose(); return 0;
                case IdPause:
                    state->paused = !state->paused;
                    SetWindowTextW(GetDlgItem(window, IdPause),
                                   state->paused ? L"Resume" : L"Pause");
                    state->setStatus(state->paused
                        ? L"Trace display paused. The source file is unchanged."
                        : L"Live trace display resumed.");
                    if (!state->paused) state->poll();
                    return 0;
                case IdClear:
                    SetWindowTextW(GetDlgItem(window, IdText), L"");
                    state->setStatus(
                        L"The view was cleared. The source trace was not modified.");
                    return 0;
                case IdPin: state->togglePinned(); return 0;
                case IdClose: PostMessageW(window, WM_CLOSE, 0, 0); return 0;
            }
            break;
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

bool Window::initialize(HINSTANCE instance, const PortablePaths *paths,
                        workbench::Settings *settings,
                        std::wstring *error) {
    if (!instance || !paths) {
        if (error)
            *error = L"live log window initialization is incomplete.";
        return false;
    }
    impl_->instance = instance;
    impl_->paths = paths;
    impl_->settings = settings;
    impl_->logPath = paths->sessionLog;
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.style = CS_HREDRAW | CS_VREDRAW;
    windowClass.lpfnWndProc = windowProcedure;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.hIcon = kiki::native::applicationIcon(instance);
    windowClass.lpszClassName = kWindowClassName;
    if (!RegisterClassExW(&windowClass) &&
        GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        if (error)
            *error = L"Windows could not register the live log window.";
        return false;
    }
    if (error) error->clear();
    return true;
}

void Window::show(const std::wstring &path) {
    if (!path.empty() && path != impl_->logPath) {
        impl_->logPath = path;
        impl_->reader.reset();
        impl_->paused = false;
        if (impl_->window) {
            SetWindowTextW(GetDlgItem(impl_->window, IdText), L"");
            SetWindowTextW(GetDlgItem(impl_->window, IdPath), path.c_str());
            SetWindowTextW(GetDlgItem(impl_->window, IdPause), L"Pause");
        }
    }
    if (!impl_->window) {
        const std::wstring title = workspace_title::taskbarTitle(
            workspace_title::Role::LiveLog, {});
        impl_->window = tool_chrome::createTopLevelWindow(
            impl_->instance, kWindowClassName, title.c_str(), 1040, 720,
            impl_.get(), false);
        if (impl_->window) {
            tool_placement::apply(
                impl_->window, *impl_->paths, kPlacementScope, kPlacementKey,
                kPlacementDefaults, false, &impl_->pinPreferenceExplicit);
            tool_chrome::syncAlwaysOnTopMenuItem(impl_->window);
        }
    }
    if (!impl_->window) return;
    impl_->applyTheme();
    impl_->poll();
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

void Window::refresh() {
    if (impl_->window && IsWindowVisible(impl_->window)) impl_->applyTheme();
}

void Window::close() {
    if (impl_->window) {
        impl_->savePlacement();
        ShowWindow(impl_->window, SW_HIDE);
    }
}

}  // namespace kiki::native::live_log
