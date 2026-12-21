#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "DialogChrome.h"
#include "ProgressPopup.h"
#include "SetupProgress.h"
#include "platform/windows/style/Surface.h"
#include "platform/windows/style/Style.h"

#include <algorithm>
#include <cmath>

namespace kiki::native::progress_popup {
namespace {

constexpr wchar_t kClassName[] = L"KikiGadgetProgressPopup";
constexpr int kMinimize = 7001;
constexpr int kClose = 7002;
constexpr int kCancel = IDCANCEL;
constexpr UINT_PTR kMarqueeTimer = 1;
constexpr UINT kMarqueeIntervalMilliseconds = 30;
/* The marquee sweeps one track length every kMarqueeSpan / kMarqueeStep
 * timer ticks. */
constexpr int kMarqueeSpan = 1000;
constexpr int kMarqueeStep = 9;
constexpr int kMarqueeSegmentPercent = 28;

constexpr int kSpinnerWidth = 54;
constexpr int kSpinnerCenter = (dialog_chrome::headerHeight + guided::standardTop - 16) / 2;

}  // namespace

struct Window::Impl {
    HINSTANCE instance = nullptr;
    HWND window = nullptr;
    HWND owner = nullptr;
    bool ownerWasEnabled = false;
    Presentation presentation = Presentation::Standard;
    std::wstring title;
    std::wstring phase;
    std::wstring detail;
    std::function<void()> onCancel;
    bool cancelEnabled = true;
    bool indeterminate = false;
    bool showSpinner = false;
    bool measured = false;
    unsigned percent = 0;
    int marqueeOffset = 0;
    tool_chrome::ThemeBrushes brushes;
    HFONT detailFont = nullptr;

    bool cancellable() const { return static_cast<bool>(onCancel); }
    bool setup() const { return presentation == Presentation::GuidedSetup && !cancellable(); }
    int scaled(int logical) const {
        return tool_chrome::scaled(window, logical);
    }
    RECT barRect() const {
        RECT client{};
        GetClientRect(window, &client);
        return guided::bar(window, client, setup());
    }
    RECT detailRect() const {
        const auto track = barRect();
        return {track.left, scaled(dialog_chrome::headerHeight), track.right, track.top};
    }
    void invalidateProgress() const {
        RECT bounds = barRect();
        if (!setup()) bounds.bottom = scaled(guided::standardHeight);
        invalidate(bounds);
    }
    void invalidate(const RECT &bounds) const {
        if (window) InvalidateRect(window, &bounds, FALSE);
    }
    void setSpinner(bool visible) {
        if (showSpinner == visible) return;
        showSpinner = visible;
        if (!window || setup()) return;
        // Both text lines shift to make space for the spinner.
        invalidate(detailRect());
    }
    void createFonts();
    void releaseFonts();
    void layout();
    void paint(HDC device, const RECT &client) const;
    void requestCancel();
};

void Window::Impl::createFonts() {
    releaseFonts();
    const UINT dpi = GetDpiForWindow(window);
    detailFont = custom_window_chrome::createScaledFont(dpi, kiki::native::ui_style::font::detailPoints, FW_NORMAL);
}

void Window::Impl::releaseFonts() {
    if (detailFont) DeleteObject(detailFont);
    detailFont = nullptr;
}

void Window::Impl::layout() {
    if (setup()) {
        RECT client{};
        GetClientRect(window, &client);
        MoveWindow(GetDlgItem(window, kMinimize), client.right - scaled(58), scaled(27),
                   scaled(34), scaled(34), TRUE);
        return;
    }
    dialog_chrome::layoutCaption(window, {kMinimize, kClose});
    if (cancellable()) dialog_chrome::layoutActions(window, {{kCancel, 120}});
}

void Window::Impl::paint(HDC device, const RECT &client) const {
    const tool_theme::Theme &theme = brushes.theme();
    const RECT track = barRect();

    RECT filled = track;
    const int width = track.right - track.left;
    if (indeterminate) {
        const int segment = width * kMarqueeSegmentPercent / 100;
        const int start = track.left +
            (width + segment) * marqueeOffset / kMarqueeSpan - segment;
        filled.left = std::max<LONG>(track.left, start);
        filled.right = std::min<LONG>(track.right, start + segment);
    } else {
        filled.right = track.left +
            width * static_cast<int>(std::min(100u, percent)) / 100;
    }
    if (setup() && guided::paint(window, device, client, theme, title, phase, detail, detailFont, filled)) return;

    const auto c = dialog_chrome::colors(theme);
    const auto dpi = dpi_scaling::forWindow(window);
    if (setup()) {
        // Direct2D fallback for the compact installer.
        dialog_chrome::paintHeader(window, device, client, theme, title, phase);
        guided::paintDetail(device, detailRect(), detail, detailFont, c.text);
        ui_style::form::progress(device, window, track, filled, theme);
        return;
    }

    dialog_chrome::paintHeader(window, device, client, theme, title, {}, cancellable() ? 2 : 1);
    RECT panel = detailRect();
    panel.bottom -= scaled(16);
    ui_style::toolPanel(window, device, panel, theme, c.well, c.line);
    const int left = panel.left + scaled(showSpinner ? kSpinnerWidth : 16);
    const int right = panel.right - scaled(16);
    if (!phase.empty()) {
        const int y = detail.empty() ? (panel.top + panel.bottom) / 2 : panel.top + scaled(26);
        ui_style::drawLabel(device, {left, y - scaled(16), right, y + scaled(16)}, dpi, phase,
                            c.well, c.text, ui_style::surface_style::item, true);
    }
    guided::paintDetail(device, {left, panel.top + scaled(phase.empty() ? 10 : 44),
                                 right, panel.bottom - scaled(8)}, detail, detailFont, c.muted);
    auto progress = theme;
    progress.accent = c.green;
    ui_style::form::progress(device, window, track, filled, progress);
    const auto label = measured ? std::to_wstring(std::min(percent, 100u)) + L"%" : L"In progress";
    ui_style::drawLabel(device, {track.left, track.bottom + scaled(10), track.right - scaled(156),
                        scaled(guided::standardHeight - 20)}, dpi, label, theme.background,
                        measured ? c.green : c.muted, ui_style::surface_style::item, measured);
    if (showSpinner) {
        const int centerX = track.left + scaled(kSpinnerWidth / 2);
        const int centerY = scaled(kSpinnerCenter);
        const int head = marqueeOffset * 12 / kMarqueeSpan;
        for (int dot = 0; dot < 12; ++dot) {
            const double angle = dot * 6.283185307 / 12.0;
            const int x = centerX + static_cast<int>(std::cos(angle) * scaled(9));
            const int y = centerY + static_cast<int>(std::sin(angle) * scaled(9));
            const int strength = 12 - (head - dot + 12) % 12;
            const COLORREF color = tool_theme::blendColor(c.well, c.accent, strength, 12);
            const int radius = scaled(2);
            ui_style::fillSurface(device, RECT{x - radius, y - radius, x + radius + 1, y + radius + 1},
                        color, color, radius * 2);
        }
    }
}

void Window::Impl::requestCancel() {
    if (!cancellable() || !cancelEnabled) return;
    const auto callback = onCancel;
    callback();
}

LRESULT CALLBACK Window::procedure(HWND window, UINT message, WPARAM wParam,
                                   LPARAM lParam) {
    auto *state = reinterpret_cast<Impl *>(
        GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto *create = reinterpret_cast<const CREATESTRUCTW *>(lParam);
        state = static_cast<Impl *>(create->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(state));
        state->window = window;
        return TRUE;
    }
    if (!state) return DefWindowProcW(window, message, wParam, lParam);
    LRESULT result = 0;
    if (message == WM_DRAWITEM && state->setup()) {
        const auto &item = *reinterpret_cast<const DRAWITEMSTRUCT *>(lParam);
        const auto colors = ui_style::surface_style::colors(state->brushes.theme());
        if (item.CtlID == kMinimize && ui_style::setup::captionButton(
                item, colors, ui_style::WindowGlyph::Minimize, false)) return TRUE;
    }
    if (message != WM_DPICHANGED &&
        dialog_chrome::handleFrame(
            window, message, wParam, lParam, state->brushes,
            tool_chrome::HeaderButtons{0, kClose, kMinimize, 0}, &result))
        return result;
    switch (message) {
        case WM_CREATE:
            tool_chrome::applyFrame(window, state->brushes.theme());
            state->createFonts();
            tool_chrome::addChild(window, state->instance, L"BUTTON", L"Minimize",
                                  BS_PUSHBUTTON, kMinimize);
            if (state->cancellable()) {
                tool_chrome::addChild(window, state->instance, L"BUTTON", L"Close",
                                      BS_PUSHBUTTON, kClose);
                tool_chrome::addChild(window, state->instance, L"BUTTON",
                                      L"Cancel", BS_PUSHBUTTON | WS_TABSTOP,
                                      kCancel);
            }
            dialog_chrome::watchButtons(window);
            state->layout();
            return 0;
        case WM_SIZE:
            state->layout();
            return 0;
        case WM_DPICHANGED: {
            const auto *suggested = reinterpret_cast<const RECT *>(lParam);
            SetWindowPos(window, nullptr, suggested->left, suggested->top,
                         suggested->right - suggested->left,
                         suggested->bottom - suggested->top,
                         SWP_NOACTIVATE | SWP_NOZORDER);
            state->createFonts();
            tool_chrome::refreshChildFonts(window);
            state->layout();
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        }
        case WM_PRINTCLIENT: {
            RECT client{};
            GetClientRect(window, &client);
            state->paint(reinterpret_cast<HDC>(wParam), client);
            return 0;
        }
        case WM_PAINT:
            tool_chrome::paintBuffered(
                window, [state](HDC device, const RECT &client) {
                    state->paint(device, client);
                });
            return 0;
        case WM_TIMER:
            if (wParam == kMarqueeTimer && state->indeterminate) {
                state->marqueeOffset =
                    (state->marqueeOffset + kMarqueeStep) % kMarqueeSpan;
                state->invalidate(state->barRect());
                if (state->showSpinner && !state->setup()) {
                    RECT spinner = state->detailRect();
                    spinner.right = spinner.left + state->scaled(kSpinnerWidth);
                    state->invalidate(spinner);
                }
            }
            return 0;
        case WM_COMMAND:
            switch (LOWORD(wParam)) {
                case kMinimize:
                    ShowWindow(window, SW_MINIMIZE);
                    return 0;
                case kClose:
                case kCancel:
                    state->requestCancel();
                    return 0;
            }
            break;
        case WM_CLOSE:
            /* The owning flow closes the popup; the user can only ask. */
            state->requestCancel();
            return 0;
        case WM_DESTROY:
            KillTimer(window, kMarqueeTimer);
            state->releaseFonts();
            state->window = nullptr;
            return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

Window::Window() : impl_(std::make_unique<Impl>()) {}

Window::~Window() {
    close(false);
}

bool Window::show(HINSTANCE instance, HWND owner, const std::wstring &title,
                  std::wstring_view launchpadPalette,
                  std::function<void()> onCancel, OwnerMode ownerMode,
                  Presentation presentation) {
    if (impl_->window) return true;
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.style = CS_HREDRAW | CS_VREDRAW;
    windowClass.lpfnWndProc = procedure;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = kClassName;
    if (!RegisterClassExW(&windowClass) &&
        GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return false;
    impl_->instance = instance;
    impl_->owner = owner;
    impl_->presentation = presentation;
    impl_->title = title;
    impl_->onCancel = std::move(onCancel);
    impl_->cancelEnabled = true;
    impl_->indeterminate = false;
    impl_->showSpinner = false;
    impl_->percent = 0;
    impl_->measured = false;
    impl_->marqueeOffset = 0;
    if (impl_->setup()) impl_->brushes.update(launchpadPalette);
    else impl_->brushes.updateDialog(launchpadPalette);
    impl_->ownerWasEnabled = ownerMode == OwnerMode::BlockInput && owner && IsWindowEnabled(owner);
    HWND window = tool_chrome::createOwnedWindow(
        instance, owner, kClassName, title.c_str(), guided::width,
        impl_->setup() ? guided::height : guided::standardHeight,
        impl_.get(), tool_chrome::OwnedWindowKind::Utility);
    if (!window) return false;
    if (impl_->ownerWasEnabled) EnableWindow(owner, FALSE);
    ShowWindow(window, SW_SHOW);
    UpdateWindow(window);
    SetForegroundWindow(window);
    return true;
}

bool Window::visible() const {
    return impl_->window && IsWindowVisible(impl_->window);
}

HWND Window::handle() const {
    return impl_->window;
}

void Window::setStatus(const std::wstring &phase,
                       const std::wstring &detail) {
    if (impl_->phase == phase && impl_->detail == detail) return;
    impl_->phase = phase;
    impl_->detail = detail;
    if (!impl_->window) return;
    InvalidateRect(impl_->window, nullptr, FALSE);
}

void Window::setPercent(unsigned percent) {
    // Leaving marquee mode changes the bar even at the previous percentage.
    if (impl_->measured && impl_->percent == percent) return;
    if (impl_->indeterminate && impl_->window)
        KillTimer(impl_->window, kMarqueeTimer);
    impl_->indeterminate = false;
    impl_->setSpinner(false);
    impl_->percent = percent;
    impl_->measured = true;
    if (impl_->window) impl_->invalidateProgress();
}

void Window::setIndeterminate(bool showSpinner) {
    if (!impl_->window) return;
    impl_->setSpinner(showSpinner);
    if (impl_->indeterminate) return;
    impl_->indeterminate = true;
    impl_->measured = false;
    SetTimer(impl_->window, kMarqueeTimer, kMarqueeIntervalMilliseconds,
             nullptr);
    impl_->invalidateProgress();
}

void Window::disableCancel() {
    impl_->cancelEnabled = false;
    if (!impl_->window) return;
    for (int id : {kCancel, kClose})
        if (HWND control = GetDlgItem(impl_->window, id)) {
            EnableWindow(control, FALSE);
            InvalidateRect(control, nullptr, FALSE);
        }
}

void Window::setCancelText(const std::wstring &text) {
    if (impl_->window) SetDlgItemTextW(impl_->window, kCancel, text.c_str());
}

void Window::close(bool restoreFocus) {
    if (impl_->window) {
        DestroyWindow(impl_->window);
        impl_->window = nullptr;
    }
    if (impl_->owner && IsWindow(impl_->owner) && impl_->ownerWasEnabled) {
        EnableWindow(impl_->owner, TRUE);
        if (restoreFocus) SetForegroundWindow(impl_->owner);
    }
    impl_->owner = nullptr;
    impl_->onCancel = nullptr;
}

}  // namespace kiki::native::progress_popup
