#pragma once

#include "../../runtime/sessions/advanced/AdvancedSession.h"
#include "../../game_library/workbench/Workbench.h"
#include "../../../platform/windows/PortableEnvironment.h"

#include <windows.h>

#include <memory>
#include <string>

namespace kiki::native::guest_system {

class Window {
public:
    struct Impl;

    Window();
    ~Window();
    Window(const Window &) = delete;
    Window &operator=(const Window &) = delete;

    bool initialize(HINSTANCE instance, advanced_session::Session *session,
                    const PortablePaths *paths,
                    workbench::Settings *settings,
                    std::wstring *error = nullptr);
    void show();
    bool visible() const;
    // True when foregroundWindow is this tool's window.
    bool inFront(HWND foregroundWindow) const;
    void refresh();
    void close();

private:
    std::unique_ptr<Impl> impl_;
};

}  // namespace kiki::native::guest_system
