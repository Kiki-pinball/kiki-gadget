#pragma once

#include "modules/workspace/shell/ToolWindowTheme.h"
#include <windows.h>
#include <objidl.h>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace kiki::launchpad::notifications {
// Renderer for non-blocking launch notes. Content
// and saved preferences belong to callers; windows never steal game focus.
class NotificationToasts {
public:
    using OpenImage = std::function<IStream *()>; // returns an owned stream
    using Hide = std::function<bool()>; // persist first; false keeps the card visible
    NotificationToasts();
    ~NotificationToasts();
    NotificationToasts(const NotificationToasts &) = delete;
    NotificationToasts &operator=(const NotificationToasts &) = delete;
    bool initialize(HINSTANCE instance, std::wstring *error = nullptr);
    void setPalette(std::wstring_view palette);
    void show(const std::wstring &key, const std::wstring &title, const std::wstring &detail,
              OpenImage image = {}, Hide hide = {});
    void clear();
private:
    struct Toast;
    struct Pending {
        std::wstring key, title, detail;
        OpenImage image;
        Hide hide;
    };
    static LRESULT CALLBACK procedure(HWND, UINT, WPARAM, LPARAM);
    static void paint(HWND, const Toast &);
    void enqueue(Pending pending);
    void spawn(const Pending &pending);
    void dismiss(Toast *toast);
    void suppress(Toast *toast);
    void reposition() const;
    HINSTANCE instance_ = nullptr;
    bool ready_ = false;
    kiki::native::tool_theme::Theme theme_ = kiki::native::tool_theme::forPalette(L"purple");
    ULONG_PTR gdiplusToken_ = 0;
    std::vector<std::unique_ptr<Toast>> active_;
    std::deque<Pending> queue_;
};
} // namespace kiki::launchpad::notifications
