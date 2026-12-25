#pragma once

#include "../../platform/windows/PortableEnvironment.h"
#include "modules/diagnostics/ic_player/AvatarDownload.h"
#include "modules/diagnostics/ic_player/PlayerAction.h"
#include "../../modules/runtime/sessions/remote/RemoteSession.h"
#include "../../modules/runtime/host/RuntimeHost.h"
#include "../../modules/game_library/workbench/Workbench.h"
#include "modules/workspace/tooling/FirmwareArtworkProvider.h"

#include <windows.h>

#include <memory>
#include <functional>
#include <string>

namespace kiki::native::playtest { struct Scenario; }

namespace kiki::native::workspace {

constexpr UINT kRomWindowClosedMessage = WM_APP + 20;
constexpr UINT kManagedVpxLaunchMessage = WM_APP + 21;
constexpr UINT kOpenLogsMessage = WM_APP + 23;
enum class ToolWindow {
    Switches,
    Lights,
    Topper,
    Devices,
    Mechanisms,
    Charts,
    Playtests,
    SecondDisplay,
    GuestSystem,
    InsiderConnected,
    LedReplay,
    Expression,
    Performance,
};

struct PlayfieldSources {
    std::string model;
    std::shared_ptr<const playfield_bundles::GamePaths> games;
};

class Windows {
public:
    struct Impl;
    Windows();
    ~Windows();
    Windows(const Windows &) = delete;
    Windows &operator=(const Windows &) = delete;

    bool initialize(HINSTANCE instance, HWND mainWindow,
                    const PortablePaths *paths,
                    workbench::Settings *settings,
                    LaunchSettings *launchSettings,
                    const std::wstring *selectedGameStatePath,
                    const std::wstring *selectedGameProfileId,
                    RuntimeHost *runtime, remote::Session *remote,
                    SessionLog *log,
                    std::wstring *error = nullptr);
    void setGameScope(const std::wstring &scope, const std::wstring &title,
                      const std::wstring &tableDirectory = {},
                      const std::wstring &runtimeIdentity = {},
                      const LaunchSettings &gameSettings = {},
                      const std::wstring &tableFile = {},
                      std::function<PlayfieldSources()> playfieldSources = {});
    void setRuntime(RuntimeHost *runtime);
    std::wstring actOnPlayer(ic_player_window::PlayerAction action, const std::string &uuid);
    void setAvatarDownload(ic_player_window::AvatarDownload download);
    void setPlaytestGameActions(
        std::function<bool(const playtest::Scenario &, std::wstring *)> select,
        std::function<void()> start, std::function<bool()> starting);
    ULONGLONG beginRomSession(ULONGLONG requestedAt);
    void endRomSession();
    void showRom();
    // Automatic session entry points respect autoOpenToolkit. The manual toggle always works.
    void showPalette();
    void setRunInVpxAction(const wchar_t *label, bool enabled);
    void showPinnedPaletteForVpxSession();
    void togglePalette();
    bool paletteVisible() const;
    bool anyVisible() const;
    void showTool(ToolWindow window);
    void showLedReplayLog(const std::wstring &path);
    void showLiveLog(const std::wstring &path);
    void toggleTool(ToolWindow window);
    // Records the window that was in front when the launchpad was activated.
    // A button press activates the launchpad before its command arrives, so
    // this is the window the user saw in front when pressing; the Toolkit
    // press rule hides a tool only when that was the tool itself.
    void noteActivated(HWND previouslyForeground);
    // True while a running ROM publishes a second physical screen.
    bool secondScreenAvailable() const;
    bool secondScreenVisible() const;
    const wchar_t *secondScreenAction() const;
    void toggleSecondScreen();
    void presentPrimary();
    void refresh(bool displayChanged = false);
    void releaseSwitches();
    void handleSwitchBinding(const std::wstring &binding);
    void closeAll();
    // Returns true while the hosted editor checks for unsaved changes.
    bool deferPlayfieldToolsClose();
    void shutdownPlayfieldTools();

private:
    std::unique_ptr<Impl> impl_;
};

}  // namespace kiki::native::workspace
