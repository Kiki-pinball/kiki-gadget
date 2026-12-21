#pragma once

#include "../../../platform/windows/PortableEnvironment.h"
#include "../../game_library/workbench/Workbench.h"
#include "../../runtime/host/RuntimeHost.h"

#include <windows.h>

#include <memory>
#include <string>

namespace kiki::native::led_replay_window {

class Window {
public:
    struct Impl;
    Window();
    ~Window();
    Window(const Window &) = delete;
    Window &operator=(const Window &) = delete;

    bool initialize(HINSTANCE instance, const PortablePaths *paths,
                    workbench::Settings *settings,
                    LaunchSettings *launchSettings,
                    RuntimeHost *runtime,
                    std::wstring *error = nullptr);
    void setGame(const std::wstring &tableDirectory, const std::wstring &title,
                 const LaunchSettings &gameSettings);
    void show();
    void browserAction(const std::string &action, HWND pickerOwner = nullptr);
    std::string browserState() const;
    bool visible() const;
    void refresh();
    void openLog(const std::wstring &path);
    void close();

private:
    void ensureWindow();
    std::unique_ptr<Impl> impl_;
};

}  // namespace kiki::native::led_replay_window
