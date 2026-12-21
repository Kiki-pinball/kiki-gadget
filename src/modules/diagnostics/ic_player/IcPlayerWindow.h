#pragma once

#include "../../game_library/workbench/Workbench.h"
#include "AvatarDownload.h"
#include "PlayerAction.h"
#include "../../../platform/windows/PortableEnvironment.h"

#include <windows.h>

#include <functional>
#include <memory>
#include <string>

namespace kiki::native::advanced_session {
class Session;
}

namespace kiki::native::ic_player_window {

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
                    LaunchSettings *launchSettings,
                    const std::wstring *selectedGameStatePath,
                    const std::wstring *selectedGameProfileId,
                    std::function<void()> showNetworkMonitor,
                    std::wstring *error = nullptr);
    void show();
    std::wstring act(PlayerAction action, const std::string &uuid);
    void setAvatarDownload(AvatarDownload download);
    bool visible() const;
    // True when foregroundWindow is this window.
    bool inFront(HWND foregroundWindow) const;
    void refresh();
    void close();

private:
    std::unique_ptr<Impl> impl_;
};

}  // namespace kiki::native::ic_player_window
