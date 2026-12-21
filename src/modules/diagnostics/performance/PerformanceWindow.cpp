#include "PerformanceWindow.h"
#include "modules/workspace/shell/BrowserToolWindow.h"
#include "platform/windows/dialogs/Notice.h"
#include "WorkerClient.h"

namespace kiki::performance {
struct Window::Impl : WorkerClient {
    std::unique_ptr<kiki::native::browser_tool::Window> window;
    std::wstring palette;
    bool wanted = false, pinned = false;
    unsigned restarts = 0;
    void fail(const wchar_t *message) {
        wanted = false;
        if (stop) SetEvent(stop);
        kiki::native::notice::show(window ? window->handle() : nullptr, message,
            L"Performance Monitor", MB_OK | MB_ICONERROR);
    }
};
Window::Window() : impl_(std::make_unique<Impl>()) {}
Window::~Window() = default;
bool Window::active() const { return impl_->wanted || visible(); }
bool Window::visible() const {
    return impl_->window && impl_->window->handle() && IsWindowVisible(impl_->window->handle());
}
void Window::toggle(const kiki::native::PortablePaths &paths, const std::wstring &palette,
                    bool pinned, HWND foreground) {
    if (visible()) {
        if (impl_->window->handle() == foreground) { close(); return; }
        ShowWindow(impl_->window->handle(), SW_RESTORE);
        SetForegroundWindow(impl_->window->handle()); return;
    }
    impl_->paths = paths; impl_->palette = palette; impl_->pinned = pinned;
    impl_->wanted = true; impl_->restarts = 0;
    if (!impl_->window) impl_->window = std::make_unique<kiki::native::browser_tool::Window>(
        paths, [this] { impl_->wanted = false; }, L"Performance Monitor", L"Performance Monitor");
    if (impl_->process && WaitForSingleObject(impl_->process, 0) != WAIT_TIMEOUT) impl_->releaseProcess();
    if (!impl_->process && !impl_->start()) impl_->fail(L"Windows could not start the metrics worker.");
    // Reopen the browser even if the worker survived for a background recording.
    impl_->ready = false;
    refresh(palette);
}
void Window::refresh(const std::wstring &palette) {
    if (impl_->window) impl_->window->refresh(palette);
    if (impl_->process && WaitForSingleObject(impl_->process, 0) != WAIT_TIMEOUT) {
        impl_->releaseProcess();
        if (impl_->wanted && (!impl_->window->handle() || !IsIconic(impl_->window->handle()))) {
            if (++impl_->restarts > 2 || !impl_->start()) {
                impl_->fail(L"The metrics worker stopped. Close and reopen Performance Monitor to retry."); return;
            }
        }
    }
    if (!impl_->wanted) return;
    if (!impl_->process && visible() && !IsIconic(impl_->window->handle())) {
        if (!impl_->start()) impl_->fail(L"Windows could not restart the metrics worker.");
    }
    if (!impl_->process || impl_->ready) return;
    const auto url = impl_->url();
    if (!url.empty()) {
        impl_->ready = impl_->window->show(url, palette, impl_->pinned, false);
        if (!impl_->ready) impl_->fail(L"Windows could not open the Performance Monitor browser.");
    } else if (GetTickCount64() - impl_->started > 10000)
        impl_->fail(L"The metrics worker did not become ready within ten seconds.");
}
void Window::close() {
    impl_->wanted = false;
    if (impl_->window && impl_->window->handle()) {
        impl_->window->hide(); // Persist window placement before releasing browser content.
        DestroyWindow(impl_->window->handle());
    }
}
} // namespace kiki::performance
