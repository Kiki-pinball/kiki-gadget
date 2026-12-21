#pragma once
#include "platform/windows/PortableEnvironment.h"
#include <functional>
#include <memory>

namespace kiki::native::browser_tool {
class Window {
  public:
    Window(const PortablePaths &paths, std::function<void()> onClose,
           std::wstring title = L"Playfield Tools", std::wstring placementKey = L"LED Replay Browser",
           int cascade = 0);
    ~Window();
    bool show(const std::wstring &url, const std::wstring &palette, bool preferPinned,
              bool preserveView = false);
    void refresh(const std::wstring &palette);
    // Renames the header and taskbar entry; the window is named for its content.
    void setTitle(std::wstring title);
    HWND handle() const;
    void hide();
    void confirmClose(std::function<void(bool)> completed);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace kiki::native::browser_tool
