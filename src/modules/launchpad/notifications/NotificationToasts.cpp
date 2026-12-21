#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "platform/windows/style/ControlSurface.h"
#include "NotificationToasts.h"
#include "platform/windows/style/Style.h"

#include "modules/launchpad/notes/NotificationPolicy.h"
#include "platform/windows/CheckBoxStyle.h"
#include "platform/windows/DpiScaling.h"

#include <objidl.h>

#include <gdiplus.h>

#include <algorithm>

namespace ui_style = kiki::native::ui_style;

namespace kiki::launchpad::notifications {
namespace {

constexpr wchar_t kToastClassName[] = L"KikiGadgetNotificationToast";
constexpr UINT_PTR kToastTimer = 1;
constexpr UINT kToastLifetimeMilliseconds = kiki::native::notifications::lifetimeMilliseconds;
constexpr int kHide = 10, kFooterHeight = 34;
constexpr int kToastWidth = 340;
constexpr int kToastHeight = 92;
constexpr int kMessageMaximumHeight = 300;
constexpr int kMessageMargin = 12;
constexpr float kMessageTitleSize = 14.0f;
constexpr float kMessageDetailSize = 15.0f;
constexpr int kToastGap = 10;
constexpr int kToastMargin = 16;
constexpr std::size_t kMaximumVisible = 4;

int systemScaled(int logical) {
    return kiki::native::dpi_scaling::pixels(static_cast<int>(GetDpiForSystem()), logical);
}

Gdiplus::Color toastColor(COLORREF color, BYTE alpha = 255) {
    return Gdiplus::Color(alpha, GetRValue(color), GetGValue(color),
                          GetBValue(color));
}

}  // namespace

struct NotificationToasts::Toast {
    NotificationToasts *owner = nullptr;
    HWND window = nullptr;
    std::wstring key, title, detail;
    Hide hide;
    HFONT font = nullptr;
    UINT fontDpi = 0;
    UINT layoutDpi = 0;
    bool message = false;       // text-only card sized to its paragraph
    int height = kToastHeight;  // logical pixels
    IStream *stream = nullptr;
    std::unique_ptr<Gdiplus::Image> icon;

    ~Toast() {
        icon.reset();
        if (stream) stream->Release();
        if (window) {
            /* Detach before destroying so the teardown messages never touch
             * this object while it is being freed. */
            SetWindowLongPtrW(window, GWLP_USERDATA, 0);
            KillTimer(window, kToastTimer);
            DestroyWindow(window);
        }
        if (font) DeleteObject(font);
    }
};

LRESULT CALLBACK NotificationToasts::procedure(HWND window, UINT message,
                                        WPARAM wParam, LPARAM lParam) {
    auto *toast = reinterpret_cast<Toast *>(
        GetWindowLongPtrW(window, GWLP_USERDATA));
    switch (message) {
        case WM_NCCREATE: {
            const auto *create = reinterpret_cast<const CREATESTRUCTW *>(lParam);
            SetWindowLongPtrW(window, GWLP_USERDATA,
                              reinterpret_cast<LONG_PTR>(create->lpCreateParams));
            return TRUE;
        }
        case WM_DPICHANGED:
            if(toast && toast->owner)toast->owner->reposition();
            InvalidateRect(window,nullptr,FALSE);
            return 0;
        case WM_MOUSEACTIVATE:
            /* The click still arrives; the game keeps the keyboard. */
            return MA_NOACTIVATE;
        case WM_COMMAND:
            if (toast && toast->owner && LOWORD(wParam) == kHide && HIWORD(wParam) == BN_CLICKED) {
                toast->owner->suppress(toast);
                return 0;
            }
            break;
        case WM_TIMER:
        case WM_LBUTTONDOWN:
            if (toast && toast->owner) toast->owner->dismiss(toast);
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            if (toast) {
                paint(window, *toast);
                return 0;
            }
            break;
        default:
            break;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

/* The height a text-only card needs for its title and wrapped detail, in
 * logical pixels, measured with the fonts paint() uses. */
int messageHeight(const std::wstring &title, const std::wstring &detail) {
    HDC screen = GetDC(nullptr);
    int height = kToastHeight;
    {
        Gdiplus::Graphics graphics(screen);
        Gdiplus::FontFamily family(ui_style::font::bodyFace);
        Gdiplus::Font titleFont(&family, kMessageTitleSize,
                                Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font detailFont(&family, kMessageDetailSize,
                                 Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        const float width =
            static_cast<float>(kToastWidth - kMessageMargin * 2);
        Gdiplus::RectF titleBox, detailBox;
        graphics.MeasureString(title.c_str(), -1, &titleFont,
                               Gdiplus::RectF(0, 0, width, 1000), &titleBox);
        graphics.MeasureString(detail.c_str(), -1, &detailFont,
                               Gdiplus::RectF(0, 0, width, 1000), &detailBox);
        height = kMessageMargin + static_cast<int>(titleBox.Height + 0.5f) +
                 kMessageMargin / 2 +
                 static_cast<int>(detailBox.Height + 0.5f) + kMessageMargin;
    }
    ReleaseDC(nullptr, screen);
    return std::clamp(height, kToastHeight, kMessageMaximumHeight);
}

void paintMessage(Gdiplus::Graphics &graphics, const RECT &client,
                  const std::wstring &title, const std::wstring &detail,
                  const kiki::native::tool_theme::Theme &theme, UINT dpi) {
    const auto scale = [&](float value) {
        return value * static_cast<float>(dpi) / 96.0f;
    };
    const float margin = scale(static_cast<float>(kMessageMargin));
    Gdiplus::FontFamily family(ui_style::font::bodyFace);
    Gdiplus::Font titleFont(&family, scale(kMessageTitleSize),
                            Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font detailFont(&family, scale(kMessageDetailSize),
                             Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::SolidBrush accent(toastColor(theme.accent));
    Gdiplus::SolidBrush text(toastColor(theme.text));
    const float width = static_cast<float>(client.right) - margin * 2;
    Gdiplus::RectF titleBox;
    graphics.MeasureString(title.c_str(), -1, &titleFont,
                           Gdiplus::RectF(0, 0, width, 1000), &titleBox);
    graphics.DrawString(title.c_str(), -1, &titleFont,
                        Gdiplus::RectF(margin, margin, width, titleBox.Height),
                        nullptr, &accent);
    const float detailTop = margin + titleBox.Height + margin / 2;
    graphics.DrawString(
        detail.c_str(), -1, &detailFont,
        Gdiplus::RectF(margin, detailTop, width,
                       static_cast<float>(client.bottom) - detailTop - margin),
        nullptr, &text);
}

void NotificationToasts::paint(HWND window, const Toast &toast) {
    PAINTSTRUCT paintState{};
    HDC dc = BeginPaint(window, &paintState);
    RECT client{};
    GetClientRect(window, &client);
    HDC buffer = CreateCompatibleDC(dc);
    HBITMAP bitmap = CreateCompatibleBitmap(dc, std::max(1L, client.right),
                                            std::max(1L, client.bottom));
    HGDIOBJ previous = SelectObject(buffer, bitmap);
    const auto &theme = toast.owner->theme_;
    const auto colors = ui_style::surface_style::colors(theme);
    if (!ui_style::drawControl(buffer, client, GetDpiForWindow(window), colors.group,
        [&](auto &s, float w, float h) {
            s.box(.5f, .5f, w-1, h-1, colors.group, ui_style::surface_style::actionCorner, colors.line);
            s.line(3, 14, 3, h-14, colors.accent, 3);
        })) {
        const auto brush = CreateSolidBrush(theme.panel);
        FillRect(buffer, &client, brush);
        DeleteObject(brush);
    }
    Gdiplus::Graphics graphics(buffer);
    graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    graphics.SetInterpolationMode(
        Gdiplus::InterpolationModeHighQualityBicubic);
    RECT content = client;
    if (toast.hide) content.bottom -= kiki::native::dpi_scaling::scaled(window, kFooterHeight);
    if (toast.message) {
        paintMessage(graphics, content, toast.title, toast.detail, theme,
                     GetDpiForWindow(window));
        BitBlt(dc, 0, 0, client.right, client.bottom, buffer, 0, 0, SRCCOPY);
        SelectObject(buffer, previous);
        DeleteObject(bitmap);
        DeleteDC(buffer);
        EndPaint(window, &paintState);
        return;
    }

    const int margin = kiki::native::dpi_scaling::pixels(static_cast<int>(GetDpiForWindow(window)), 12);
    const int iconSize = content.bottom - margin * 2;
    int textLeft = margin;
    if (toast.icon && toast.icon->GetLastStatus() == Gdiplus::Ok) {
        Gdiplus::SolidBrush glow(toastColor(theme.accent, 36));
        graphics.FillEllipse(&glow, margin, margin, iconSize, iconSize);
        graphics.DrawImage(toast.icon.get(),
                           Gdiplus::Rect(margin, margin, iconSize, iconSize));
        textLeft = margin * 2 + iconSize;
    }
    Gdiplus::FontFamily family(ui_style::font::bodyFace);
    Gdiplus::Font titleFont(&family,
                            static_cast<Gdiplus::REAL>(iconSize) * 0.26f,
                            Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font detailFont(&family,
                             static_cast<Gdiplus::REAL>(iconSize) * 0.34f,
                             Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::SolidBrush accent(toastColor(theme.accent));
    Gdiplus::SolidBrush text(toastColor(theme.text));
    graphics.DrawString(toast.title.c_str(), -1, &titleFont,
                        Gdiplus::PointF(static_cast<float>(textLeft),
                                        static_cast<float>(margin)),
                        &accent);
    graphics.DrawString(
        toast.detail.c_str(), -1, &detailFont,
        Gdiplus::RectF(static_cast<float>(textLeft),
                       static_cast<float>(margin + iconSize / 3 + margin / 2),
                       static_cast<float>(client.right - textLeft - margin),
                       static_cast<float>(content.bottom - margin)),
        nullptr, &text);
    BitBlt(dc, 0, 0, client.right, client.bottom, buffer, 0, 0, SRCCOPY);
    SelectObject(buffer, previous);
    DeleteObject(bitmap);
    DeleteDC(buffer);
    EndPaint(window, &paintState);
}

NotificationToasts::NotificationToasts() = default;

NotificationToasts::~NotificationToasts() {
    clear();
    if (gdiplusToken_) Gdiplus::GdiplusShutdown(gdiplusToken_);
}

bool NotificationToasts::initialize(HINSTANCE instance, std::wstring *error) {
    instance_ = instance;
    Gdiplus::GdiplusStartupInput input;
    if (!gdiplusToken_ &&
        Gdiplus::GdiplusStartup(&gdiplusToken_, &input, nullptr) !=
            Gdiplus::Ok) {
        gdiplusToken_ = 0;
        if (error) *error = L"Notifications could not start their artwork support.";
        return false;
    }
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = procedure;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    windowClass.lpszClassName = kToastClassName;
    if (!RegisterClassExW(&windowClass) &&
        GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        if (error) *error = L"Notifications could not be registered.";
        return false;
    }
    ready_ = true;
    if (error) error->clear();
    return true;
}

void NotificationToasts::setPalette(std::wstring_view launchpadPalette) {
    theme_ = kiki::native::tool_theme::forPalette(launchpadPalette);
    reposition();
    for (const auto &toast : active_)
        if (toast->window) InvalidateRect(toast->window, nullptr, FALSE);
}

void NotificationToasts::show(const std::wstring &key, const std::wstring &title,
                              const std::wstring &detail, OpenImage image, Hide hide) {
    if (ready_) enqueue({key, title, detail, std::move(image), std::move(hide)});
}

void NotificationToasts::clear() {
    queue_.clear();
    active_.clear();
}

void NotificationToasts::suppress(Toast *toast) {
    const auto hide = toast->hide;
    const auto key = toast->key;
    if (!hide || !hide()) {
        SendDlgItemMessageW(toast->window, kHide, BM_SETCHECK, BST_UNCHECKED, 0);
        return;
    }
    queue_.erase(std::remove_if(queue_.begin(), queue_.end(),
        [&](const auto &entry) { return entry.key == key; }), queue_.end());
    active_.erase(std::remove_if(active_.begin(), active_.end(),
        [&](const auto &entry) { return entry->key == key; }), active_.end());
    reposition();
    while (!queue_.empty() && active_.size() < kMaximumVisible) {
        auto next = std::move(queue_.front());
        queue_.pop_front();
        spawn(next);
    }
}

void NotificationToasts::enqueue(Pending pending) {
    if (active_.size() >= kMaximumVisible) {
        queue_.push_back(std::move(pending));
        return;
    }
    spawn(pending);
}

void NotificationToasts::spawn(const Pending &pending) {
    auto toast = std::make_unique<Toast>();
    toast->owner = this;
    toast->title = pending.title;
    toast->detail = pending.detail;
    toast->key = pending.key;
    toast->hide = pending.hide;
    if (pending.image) {
        toast->stream = pending.image();
        if (toast->stream) toast->icon = std::make_unique<Gdiplus::Image>(toast->stream, FALSE);
    } else {
        toast->message = true;
        toast->height = messageHeight(toast->title, toast->detail);
    }
    if (toast->hide) toast->height += kFooterHeight;
    const int width = systemScaled(kToastWidth);
    const int height = systemScaled(toast->height);
    toast->window = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kToastClassName,
        L"", WS_POPUP | WS_CLIPCHILDREN, 0, 0, width, height, nullptr, nullptr, instance_,
        toast.get());
    if (!toast->window) return;
    if (toast->hide) {
        const auto &t = theme_;
        HWND checkbox = CreateWindowExW(0, L"BUTTON", kiki::native::notifications::hideLabel,
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
            systemScaled(kMessageMargin), height - systemScaled(kFooterHeight),
            width - systemScaled(kMessageMargin * 2), systemScaled(28), toast->window,
            reinterpret_cast<HMENU>(kHide), instance_, nullptr);
        kiki::native::check_box_style::apply(checkbox, {t.panel, t.well, t.panel, t.accent, t.text, t.muted});
    }
    if (!SetTimer(toast->window, kToastTimer, kToastLifetimeMilliseconds, nullptr)) return;
    HWND window = toast->window;
    active_.push_back(std::move(toast));
    reposition();
    ShowWindow(window, SW_SHOWNOACTIVATE);
}

void NotificationToasts::dismiss(Toast *toast) {
    const auto found = std::find_if(
        active_.begin(), active_.end(),
        [toast](const std::unique_ptr<Toast> &entry) {
            return entry.get() == toast;
        });
    if (found == active_.end()) return;
    active_.erase(found);
    reposition();
    if (!queue_.empty() && active_.size() < kMaximumVisible) {
        const Pending next = std::move(queue_.front());
        queue_.pop_front();
        spawn(next);
    }
}

void NotificationToasts::reposition() const {
    RECT work{};
    if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0)) return;
    // Cards stack upward from the corner, each as tall as its text.
    int bottom = 0;
    for (std::size_t index = 0; index < active_.size(); ++index) {
        if (!active_[index]->window) continue;
        const UINT dpi=GetDpiForWindow(active_[index]->window);
        const auto scale=[&](int value){return kiki::native::dpi_scaling::pixels(dpi, value);};
        const int width=scale(kToastWidth),height=scale(active_[index]->height),gap=scale(kToastGap),margin=scale(kToastMargin);
        if (index == 0) bottom = work.bottom - margin;
        SetWindowPos(active_[index]->window, HWND_TOPMOST,
                     work.right - margin - width, bottom - height,
                     width, height, SWP_NOACTIVATE);
        auto &toast = *active_[index];
        if (toast.layoutDpi != dpi) {
            toast.layoutDpi = dpi;
            SetWindowRgn(toast.window, CreateRoundRectRgn(0, 0, width + 1, height + 1,
                scale(16), scale(16)), TRUE);
        }
        if (toast.hide) {
            HWND checkbox = GetDlgItem(toast.window, kHide);
            MoveWindow(checkbox, scale(kMessageMargin), height - scale(kFooterHeight),
                width - scale(kMessageMargin * 2), scale(28), TRUE);
            if (toast.fontDpi != dpi) {
                HFONT previous = toast.font;
                toast.font = ui_style::createPixelFont(-scale(ui_style::font::detailPixels), FW_NORMAL, ui_style::font::bodyFace);
                toast.fontDpi = dpi;
                SendMessageW(checkbox, WM_SETFONT, reinterpret_cast<WPARAM>(toast.font), TRUE);
                if (previous) DeleteObject(previous);
            }
            kiki::native::check_box_style::apply(checkbox,
                {theme_.panel, theme_.well, theme_.panel, theme_.accent, theme_.text, theme_.muted});
        }
        bottom -= height + gap;
    }
}

}  // namespace kiki::launchpad::notifications
