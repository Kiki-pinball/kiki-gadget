#pragma once

#include "../../../platform/windows/PortableEnvironment.h"
#include "../../game_library/workbench/Workbench.h"

#include <windows.h>

#include <memory>
#include <string>

namespace kiki::native::live_log {

class Window {
public:
    struct Impl;
    Window();
    ~Window();
    Window(const Window &) = delete;
    Window &operator=(const Window &) = delete;

    bool initialize(HINSTANCE instance, const PortablePaths *paths,
                    workbench::Settings *settings,
                    std::wstring *error = nullptr);
    void show(const std::wstring &path = {});
    bool visible() const;
    void refresh();
    void close();

private:
    std::unique_ptr<Impl> impl_;
};

}  // namespace kiki::native::live_log
