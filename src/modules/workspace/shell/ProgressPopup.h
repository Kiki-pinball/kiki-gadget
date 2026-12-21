#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <functional>
#include <memory>
#include <string>
#include <string_view>

/* A themed progress popup owned by another Kiki window: the shared tool
 * header with minimize (and, when cancellable, close) icons, a phase line,
 * a detail line, and a progress strip painted in the theme because the
 * common-control bar ignores colour requests under visual styles. The
 * owner is disabled by default; KeepInteractive leaves it usable while loading.
 * Only input blocked by this popup is restored when it closes;
 * the popup keeps its own taskbar button so it can be minimized and
 * restored on its own. */
namespace kiki::native::progress_popup {

enum class OwnerMode { BlockInput, KeepInteractive };
enum class Presentation { Standard, GuidedSetup };

class Window {
public:
    Window();
    ~Window();
    Window(const Window &) = delete;
    Window &operator=(const Window &) = delete;

    /* onCancel runs when the user presses Cancel, the close icon, or
     * Alt+F4; an empty callback makes the popup uncancellable. Showing an
     * already visible popup is a no-op that reports success. */
    bool show(HINSTANCE instance, HWND owner, const std::wstring &title,
              std::wstring_view launchpadPalette,
              std::function<void()> onCancel,
              OwnerMode ownerMode = OwnerMode::BlockInput,
              Presentation presentation = Presentation::Standard);
    bool visible() const;
    HWND handle() const;
    void setStatus(const std::wstring &phase, const std::wstring &detail);
    void setPercent(unsigned percent);
    void setIndeterminate(bool showSpinner = false);
    void setCancelText(const std::wstring &text);
    /* After a cancel request: keeps the popup up but stops further cancels. */
    void disableCancel();
    /* Destroys the popup and gives the owner back its input and focus. */
    void close(bool restoreFocus = true);

private:
    struct Impl;
    static LRESULT CALLBACK procedure(HWND window, UINT message,
                                      WPARAM wParam, LPARAM lParam);
    std::unique_ptr<Impl> impl_;
};

}  // namespace kiki::native::progress_popup
