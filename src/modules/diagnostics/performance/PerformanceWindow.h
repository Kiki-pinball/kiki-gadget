#pragma once
#include "platform/windows/PortableEnvironment.h"
#include <memory>

namespace kiki::performance {
class Window {
public:
    Window();
    ~Window();
    void toggle(const kiki::native::PortablePaths &paths, const std::wstring &palette,
                bool pinned, HWND foreground);
    void refresh(const std::wstring &palette);
    void close();
    bool visible() const;
    bool active() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
