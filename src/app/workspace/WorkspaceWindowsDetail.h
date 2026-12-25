#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "WorkspaceWindowIds.h"
#include "core/AsyncSnapshot.h"
#include "DiagnosticsHost.h"
#include "modules/diagnostics/switch_history/SwitchHistoryWindow.h"
#include "modules/diagnostics/performance/PerformanceWindow.h"
#include "modules/workspace/presentation/DeviceActivity.h"
#include "WorkspaceWindows.h"
#include "platform/windows/CustomWindowChrome.h"
#include "platform/windows/dialogs/TextInputStyle.h"
#include "modules/workspace/shell/ToolWindowChrome.h"
#include "modules/workspace/shell/ToolWindowPlacement.h"
#include "modules/workspace/shell/ToolWindowTheme.h"
#include "../../modules/runtime/sessions/advanced/AdvancedSession.h"
#include "modules/runtime/checkpoints/CheckpointName.h"
#include "platform/windows/dialogs/ChoiceDialog.h"
#include "../../modules/diagnostics/guest_system/GuestSystemWindow.h"
#include "../../modules/diagnostics/ic_monitor/InsiderConnectedWindow.h"
#include "modules/diagnostics/led_replay/LedReplayWindow.h"
#include "modules/game_library/playfield/PlayfieldLayout.h"
#include "../../modules/playtest/ScenarioCatalog.h"
#include "../../modules/playtest/ScenarioRunner.h"
#include "modules/launchpad/controls/QuickSwitch.h"
#include "modules/runtime/sessions/SessionStatus.h"
#include "../../modules/diagnostics/live_log/LiveLogWindow.h"
#include "modules/workspace/presentation/WorkspaceWindowTitle.h"
#include "modules/workspace/presentation/ToolkitLayout.h"

#include <dwmapi.h>
#include <commctrl.h>
#include <gdiplus.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <uxtheme.h>
#include <windowsx.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cwctype>
#include <filesystem>
#include <map>
#include <memory>
#include <set>
#include <vector>

namespace kiki::native::workspace {
namespace playfield = kiki::game_library::playfield;

class RomBackbuffer {
public:
    RomBackbuffer() = default;
    RomBackbuffer(const RomBackbuffer &) = delete;
    RomBackbuffer &operator=(const RomBackbuffer &) = delete;
    ~RomBackbuffer() { reset(); }
    HDC acquire(HDC compatibleWith, const RECT &client);
    void reset();

private:
    HDC dc = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ previous = nullptr;
    SIZE size{};
};

struct Windows::Impl : DiagnosticsHost {
    HINSTANCE instance = nullptr;
    HWND mainWindow = nullptr;
    const PortablePaths *paths = nullptr;
    workbench::Settings *settings = nullptr;
    LaunchSettings *launchSettings = nullptr;
    RuntimeHost *runtime = nullptr;
    std::function<bool(const playtest::Scenario &, std::wstring *)> selectPlaytestGame;
    std::function<void()> startPlaytestGame;
    std::function<bool()> playtestGameStarting;
    remote::Session *remoteSession = nullptr;
    SessionLog *log = nullptr;
    std::wstring gameTitle = L"No table selected";
    std::wstring runtimeIdentity;
    std::wstring lastPalette;
    bool spikeGame = false;
    bool expressionRequested = false;
    struct ExpressionResult { bool available; ULONGLONG elapsed; };
    kiki::AsyncSnapshot<ExpressionResult> expressionLookup;
    std::wstring runInVpxLabel;
    bool runInVpxEnabled = false;
    std::uint64_t lastRemoteSequence = 0, lastAttachment = 0;
    bool wasAttached = false;
    std::uint64_t lastRuntimeSessionId = 0;
    bool lastGameStarting = false;
    ULONGLONG runtimeSessionStartedAt = 0;
    ULONGLONG lastOutputServiceAt = 0;
    guest_system::Window guestSystem;
    insider_connected::Window insiderConnected;
    led_replay_window::Window ledReplay;
    live_log::Window liveLog;
    kiki::performance::Window performance;
    ULONG_PTR gdiplusToken = 0;
    struct Context {
        Impl *owner = nullptr;
        Kind kind = Kind::Rom;
        HWND window = nullptr;
        HBRUSH background = nullptr;
        HBRUSH edit = nullptr;
        RomBackbuffer placeholderBackbuffer;
        ULONGLONG nextFrameRetry = 0;
        std::wstring rotationScope;
        unsigned secondRotation = 0;
        std::vector<RuntimeSwitchState> switchRows;
        HWND fpsTooltip = nullptr;
        std::wstring switchStatus;
        std::set<std::wstring> heldSwitches;
        std::set<std::wstring> pulsingSwitches;
        int hoveredSwitch = -1;
        ULONGLONG lastSwitchPoll = 0;
        ULONGLONG lastChartPoll = 0;
        bool pinPreferenceExplicit = false;
        bool paletteCollapsed = false;
        bool romControls = false;
        int romControlsHeight = 0;
        std::uint64_t romControlsSession = 0;
        std::map<int, std::wstring> romSwitches;
        std::set<int> romPressed;
        playfield::Layout playfieldLayout;
        std::wstring playfieldSource;
        std::wstring playfieldError;
        std::unique_ptr<Gdiplus::Image> playfieldImage;
        bool showingSwitchPlayfield = false;
        std::wstring selectedMarker;
        int bloomPercent = 20;
        ULONGLONG lastLampPoll = 0;
        std::vector<remote::DeviceState> lampRows;
        int deviceView = 0;
        device_activity::Tracker deviceActivity;
        std::wstring deviceActivitySession;
        std::wstring deviceActivityStatus;
        std::uint64_t deviceDropBaseline = 0;
        std::vector<std::array<std::wstring, 11>> deviceCells;
        ULONGLONG lastDevicePoll = 0;
        std::vector<remote::DeviceState> deviceRows;
        int deviceSortColumn = -1;      // -1: kind, then marker key
        bool deviceSortAscending = true;
        struct ChartSample { ULONGLONG time = 0; double value = 0.0; };
        std::map<std::wstring, std::vector<ChartSample>> chartHistory;
        std::vector<remote::DeviceState> chartDevices;
        int chartThreshold = 250;
        int chartDwellOnMs = 1200;
        int chartDwellOffMs = 1500;
        int chartWindowSeconds = 60;
        std::vector<playtest::Scenario> scenarios;
        std::unique_ptr<playtest::Runner> playtestRunner;
        std::wstring playtestStatus;
        bool playtestAllGames = false;
        bool playtestAwaitingRom = false;
        bool playtestStartRequestInProgress = false;
        std::wstring pendingPlaytestId;
        std::wstring pendingPlaytestAction;
        std::vector<std::wstring> checkpointNames;
        std::uint64_t lastSecondarySequence = 0;
        std::map<std::wstring, std::wstring> switchBindings;
    };
    std::array<Context, 11> contexts{};
    bool secondDisplayAutoShown = false;
    std::shared_ptr<struct LiveTopper> liveTopper;
    bool liveTopperReady = false;
    bool bareScreen = false;
    bool topperLoadReported = false;
    std::wstring topperTable;
    const wchar_t *secondScreenAction();
    void cycleScreen();
    ULONGLONG nextTopperCheck = 0;
    std::function<PlayfieldSources()> playfieldSources;
    // The window that was in front when the launchpad or the Toolkit was last
    // activated. A button press activates its own window before WM_COMMAND
    // arrives, so at press time this, not GetForegroundWindow, names the
    // window the user saw in front.
    HWND activatedFrom = nullptr;

    Context *context(Kind kind);
    // The window the user saw in front when pressing a launchpad or Toolkit
    // button; see activatedFrom.
    HWND foregroundAtPress() const;
    bool wasForeground(HWND window) const;
    bool secondScreenAvailable() const;
    std::wstring placementScope(Kind kind) const;
    void logLine(const std::wstring &line);
    bool isPinned(const Context *context) const;
    void syncPinnedUi(Context *context);
    void setPinned(Context *context, bool pinned, bool persist = true);
    void savePlacement(Context *context);
    enum class Presentation { Interactive, Deferred };
    void applyPlacement(Context *context, int defaultWidth,
                        int defaultHeight, int cascade, Presentation presentation);
    HWND create(Kind kind, Presentation presentation = Presentation::Interactive);
    void showAutomatically(Kind kind, bool pinByDefault = false);
    void toggle(Kind kind);
    void show(Kind kind);
};

using Context = Windows::Impl::Context;

using ToolTheme = tool_theme::Theme;

struct SwitchGridMetrics {
    int columns = 1;
    int rows = 1;
    int cell = 8;
    int xGap = 2;
    int yGap = 5;
    int left = 4;
    int top = 4;
};

}  // namespace kiki::native::workspace
