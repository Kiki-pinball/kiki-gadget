#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "BrowserToolWindow.h"
#include "ToolWindowChrome.h"
#include "ToolWindowPlacement.h"
#include "platform/windows/BrowserView.h"
#include <algorithm>

namespace kiki::native::browser_tool {
namespace {
constexpr wchar_t kClass[] = L"KikiPlayfieldToolsWindow";
constexpr wchar_t kScope[] = L"workspace";
constexpr tool_placement::Defaults kDefaults{1200, 800, 540, 360, 0};
constexpr int kPin = 10, kMinimize = 11, kMaximize = 12, kClose = 13;
constexpr int kButtons[]{kPin, kMinimize, kMaximize, kClose};
} // namespace
struct Window::Impl {
    PortablePaths paths;
    std::wstring title, placementKey;
    int cascade = 0;
    std::function<void()> onClose;
    HWND window = nullptr;
    tool_chrome::ThemeBrushes brushes;
    browser_view::View browser;
    std::wstring status = L"Loading Playfield Tools...";
    bool explicitPin = false;
    bool closing = false;

    void save() {
        if (window)
            tool_placement::save(window, paths, kScope, placementKey, explicitPin);
    }
    void pin() {
        explicitPin = true;
        tool_chrome::setPinned(window, !tool_chrome::pinned(window));
        save();
        InvalidateRect(GetDlgItem(window, kPin), nullptr, FALSE);
    }
    void layout() {
        RECT client{};
        GetClientRect(window, &client);
        tool_chrome::layoutHeaderIcons(window, client, kButtons, 4);
        browser.resize(tool_chrome::browserBounds(window, client, status.empty() ? 0 : 68));
        browser.visible(IsWindowVisible(window) && !IsIconic(window));
        InvalidateRect(window, nullptr, FALSE);
    }
    static LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM wp, LPARAM lp) {
        auto *self = reinterpret_cast<Impl *>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (message == WM_NCCREATE) {
            self = static_cast<Impl *>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams);
            self->window = window;
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        if (!self)
            return DefWindowProcW(window, message, wp, lp);
        switch (message) {
        case WM_CREATE:
            tool_chrome::applyFrame(window, self->brushes.theme());
            tool_chrome::addAlwaysOnTopMenuItem(window);
            for (auto [id, label] : {std::pair{kPin, L"Always on top"},
                                     {kMinimize, L"Minimize"},
                                     {kMaximize, L"Maximize"},
                                     {kClose, L"Close"}})
                tool_chrome::addChild(window, GetModuleHandleW(nullptr), L"BUTTON", label,
                                      WS_TABSTOP, id);
            return 0;
        case WM_NCCALCSIZE:
            /* The whole window is client area. On a resize the system copies
             * the old client bits into the new one and validates them after
             * WM_SIZE ran, which would keep the header buttons' old images
             * beside their new places; WVR_REDRAW has it repaint everything. */
            if (wp)
                return WVR_REDRAW;
            break;
        case WM_NCHITTEST:
            return tool_chrome::hitTest(window, lp, kButtons, 4);
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            tool_chrome::paintBuffered(window, [self](HDC dc, const RECT &client) {
                tool_chrome::paintHeader(self->window, dc, client, self->brushes.theme(),
                                         self->title.c_str(), 230);
                if (!self->status.empty()) {
                    RECT text = client;
                    text.left += tool_chrome::scaled(self->window, 16);
                    text.right -= tool_chrome::scaled(self->window, 16);
                    text.top =
                        std::max<LONG>(tool_chrome::headerHeight(self->window),
                                       client.bottom - tool_chrome::scaled(self->window, 68));
                    text.bottom -= tool_chrome::scaled(self->window, 8);
                    const auto font = reinterpret_cast<HFONT>(
                        SendDlgItemMessageW(self->window, kClose, WM_GETFONT, 0, 0));
                    const auto old = SelectObject(dc, font);
                    SetBkMode(dc, TRANSPARENT);
                    SetTextColor(dc, self->brushes.theme().text);
                    DrawTextW(dc, self->status.c_str(), -1, &text,
                              DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
                    SelectObject(dc, old);
                }
            });
            return 0;
        case WM_DRAWITEM: {
            const auto *item = reinterpret_cast<DRAWITEMSTRUCT *>(lp);
            if (item->CtlID == kMaximize)
                tool_chrome::drawButton(
                    item, self->brushes.theme(),
                    tool_theme::minimizeButton((item->itemState & ODS_SELECTED) != 0),
                    IsZoomed(window) ? tool_chrome::Glyph::Restore : tool_chrome::Glyph::Maximize,
                    false);
            else
                tool_chrome::drawStandardButton(item, self->brushes.theme(),
                                                {kPin, kClose, kMinimize, 0});
            return TRUE;
        }
        case WM_COMMAND:
            if (HIWORD(wp) != BN_CLICKED || !lp)
                break;
            switch (LOWORD(wp)) {
            case kPin:
                self->pin();
                return 0;
            case kClose:
                SendMessageW(window, WM_CLOSE, 0, 0);
                return 0;
            case kMinimize:
                ShowWindow(window, SW_MINIMIZE);
                return 0;
            case kMaximize:
                ShowWindow(window, IsZoomed(window) ? SW_RESTORE : SW_MAXIMIZE);
                return 0;
            }
            break;
        case WM_SYSCOMMAND:
            if ((wp & 0xfff0) == tool_chrome::kAlwaysOnTopCommand) {
                self->pin();
                return 0;
            }
            break;
        case WM_SETFOCUS:
            self->browser.focus();
            return 0;
        case WM_MOVE:
            self->browser.moved();
            break;
        case WM_SIZE:
        case WM_SHOWWINDOW:
            self->layout();
            return 0;
        case WM_DPICHANGED: {
            const auto *rect = reinterpret_cast<const RECT *>(lp);
            SetWindowPos(window, nullptr, rect->left, rect->top, rect->right - rect->left,
                         rect->bottom - rect->top, SWP_NOACTIVATE | SWP_NOZORDER);
            tool_chrome::refreshChildFonts(window);
            self->layout();
            return 0;
        }
        case WM_GETMINMAXINFO: {
            auto *limits = reinterpret_cast<MINMAXINFO *>(lp);
            limits->ptMinTrackSize = {tool_chrome::scaled(window, kDefaults.minimumWidth),
                                      tool_chrome::scaled(window, kDefaults.minimumHeight)};
            MONITORINFO monitor{};
            monitor.cbSize = sizeof(monitor);
            if (GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor)) {
                limits->ptMaxPosition = {monitor.rcWork.left - monitor.rcMonitor.left,
                                         monitor.rcWork.top - monitor.rcMonitor.top};
                limits->ptMaxSize = {monitor.rcWork.right - monitor.rcWork.left,
                                     monitor.rcWork.bottom - monitor.rcWork.top};
            }
            return 0;
        }
        case WM_CLOSE:
            if (self->closing)
                return 0;
            self->closing = true;
            self->browser.confirmClose([self](bool accepted) {
                self->closing = false;
                if (!accepted)
                    return;
                self->save();
                self->browser.close();
                if (self->onClose)
                    self->onClose();
                DestroyWindow(self->window);
            });
            return 0;
        case WM_DESTROY:
            self->browser.close();
            break;
        case WM_NCDESTROY:
            self->window = nullptr;
            SetWindowLongPtrW(window, GWLP_USERDATA, 0);
            break;
        }
        return DefWindowProcW(window, message, wp, lp);
    }
};
Window::Window(const PortablePaths &paths, std::function<void()> onClose,
               std::wstring title, std::wstring placementKey, int cascade)
    : impl_(std::make_unique<Impl>()) {
    impl_->paths = paths;
    impl_->title = std::move(title);
    impl_->placementKey = std::move(placementKey);
    impl_->cascade = cascade;
    impl_->onClose = std::move(onClose);
}
Window::~Window() {
    impl_->save();
    impl_->browser.close();
    if (impl_->window)
        DestroyWindow(impl_->window);
}
bool Window::show(const std::wstring &url, const std::wstring &palette, bool preferPinned,
                  bool preserveView) {
    refresh(palette);
    if (!impl_->window) {
        WNDCLASSEXW cls{};
        cls.cbSize = sizeof(cls);
        cls.hInstance = GetModuleHandleW(nullptr);
        cls.lpfnWndProc = Impl::procedure;
        cls.lpszClassName = kClass;
        cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        if (!RegisterClassExW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
            return false;
        if (!tool_chrome::createTopLevelWindow(cls.hInstance, kClass,
                                               impl_->title.c_str(), kDefaults.width,
                                               kDefaults.height, impl_.get(), preferPinned))
            return false;
        SetWindowLongPtrW(impl_->window, GWL_STYLE,
                          GetWindowLongPtrW(impl_->window, GWL_STYLE) | WS_CLIPCHILDREN);
        auto defaults = kDefaults;
        defaults.cascade = impl_->cascade;
        tool_placement::apply(impl_->window, impl_->paths, kScope, impl_->placementKey, defaults, preferPinned,
                              &impl_->explicitPin);
    }
    ShowWindow(impl_->window, IsIconic(impl_->window) ? SW_RESTORE : SW_SHOW);
    SetForegroundWindow(impl_->window);
    impl_->browser.open(
        impl_->window, impl_->paths.dataRoot, url,
        [self = impl_.get()](const std::wstring &text) {
            self->status = text;
            self->layout();
        },
        preserveView);
    impl_->layout();
    return true;
}
void Window::refresh(const std::wstring &palette) {
    if (impl_->brushes.update(palette) && impl_->window) {
        tool_chrome::applyFrame(impl_->window, impl_->brushes.theme());
        RedrawWindow(impl_->window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
    }
}
void Window::setTitle(std::wstring title) {
    if (impl_->title == title) return;
    impl_->title = std::move(title);
    if (!impl_->window) return;
    SetWindowTextW(impl_->window, impl_->title.c_str());
    InvalidateRect(impl_->window, nullptr, FALSE);
}
HWND Window::handle() const { return impl_->window; }
void Window::hide() {
    if (!impl_->window) return;
    impl_->save();
    ShowWindow(impl_->window, SW_HIDE);
    impl_->browser.visible(false);
    if (impl_->onClose) impl_->onClose();
}
void Window::confirmClose(std::function<void(bool)> completed) {
    if (impl_->window) {
        ShowWindow(impl_->window, IsIconic(impl_->window) ? SW_RESTORE : SW_SHOW);
        SetForegroundWindow(impl_->window);
    }
    impl_->browser.confirmClose(std::move(completed));
}
} // namespace kiki::native::browser_tool
