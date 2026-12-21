#pragma once

#include "../../runtime/sessions/advanced/AdvancedSession.h"
#include "../ic_player/IcPlayerWindow.h"
#include "../../game_library/workbench/Workbench.h"
#include "../../../platform/windows/PortableEnvironment.h"

#include <windows.h>

#include <memory>
#include <string>

namespace kiki::native::insider_connected {

// Standalone monitor, also hosted by Lite's isolated Test ROM process.
class Monitor {
public:
    struct Impl;
    Monitor();
    ~Monitor();
    bool initialize(HINSTANCE instance, advanced_session::Session *session,
                    const PortablePaths *paths, workbench::Settings *settings,
                    std::wstring *error = nullptr);
    void show();
    bool visible() const;
    bool inFront(HWND foregroundWindow) const;
    void refresh();
    void close();
private:
    std::unique_ptr<Impl> impl_;
};

class Window {
    Monitor monitor_;
    ic_player_window::Window players_;
public:
    bool initialize(HINSTANCE instance, advanced_session::Session *session,
                    const PortablePaths *paths,
                    workbench::Settings *settings,
                    LaunchSettings *launchSettings,
                    const std::wstring *selectedGameStatePath,
                    const std::wstring *selectedGameProfileId,
                    std::wstring *error = nullptr) {
        return monitor_.initialize(instance, session, paths, settings, error) &&
            players_.initialize(instance, session, paths, settings, launchSettings,
                selectedGameStatePath, selectedGameProfileId, [this] { monitor_.show(); }, error);
    }
    void show() { players_.show(); }
    std::wstring act(ic_player_window::PlayerAction action, const std::string &uuid) {
        return players_.act(action, uuid);
    }
    void setAvatarDownload(ic_player_window::AvatarDownload download) {
        players_.setAvatarDownload(std::move(download));
    }
    bool visible() const { return players_.visible() || monitor_.visible(); }
    bool inFront(HWND window) const { return players_.inFront(window) || monitor_.inFront(window); }
    void refresh() { players_.refresh(); monitor_.refresh(); }
    void close() { players_.close(); monitor_.close(); }
};

}  // namespace kiki::native::insider_connected
