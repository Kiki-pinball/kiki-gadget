#pragma once

#include "modules/workspace/presentation/LightView.h"
#include "LedReplay.h"
#include "ProtocolKnowledge.h"
#include "LedReplayReports.h"
#include "RuntimeLightingPlayback.h"
#include <commctrl.h>
#include "LedReplayWindow.h"
#include "modules/workspace/shell/ToolWindowChrome.h"
#include "modules/workspace/shell/ToolWindowPlacement.h"

#include <array>
#include <atomic>
#include <future>
#include <string>

namespace kiki::native::led_replay_window {

struct Window::Impl {
    HINSTANCE instance = nullptr;
    HWND window = nullptr;
    HWND dialogOwner = nullptr;
    const PortablePaths *paths = nullptr;
    workbench::Settings *settings = nullptr;
    LaunchSettings *launchSettings = nullptr;
    RuntimeHost *runtime = nullptr;
    tool_chrome::ThemeBrushes brushes;
    HFONT fixedFont = nullptr;
    bool pinPreferenceExplicit = false;
    std::wstring logPath;
    led_replay::ReplayGame selectedGame, replayGame;
    game_library::playfield::Layout playfieldLayout;
    std::unique_ptr<Gdiplus::Image> playfieldImage;
    std::wstring playfieldError;
    std::wstring selectedLamp;
    led_replay::Comparison comparison;
    led_replay::Playback playback;
    bool runtimeRendering = true;
    std::wstring runtimeA, runtimeB, runtimeInputDescription;
    std::array<led_replay::RuntimeLightingTimeline, 2> runtimeTimelines;
    std::vector<led_replay::RuntimeLightingPoint> runtimeDifferences;
    std::atomic<unsigned> renderingRuntime{0};
    std::atomic<std::uint64_t> renderingMs{0};
    void chooseRuntime(bool candidate);
    void runtimeLabels();
    void loadRuntimePreferences();
    void saveRuntimePreferences();
    std::wstring runtimeReport() const;
    int lampLevel(bool current, std::size_t index) const;
    std::vector<led_replay::LampInfo> lampInventory;
    struct LoadResult {
        led_replay::ReplayGame game;
        led_replay::Comparison comparison;
        std::vector<led_replay::LampInfo> lamps;
        std::wstring error;
        std::wstring coverage;
        std::wstring runtimeInputDescription;
        std::array<led_replay::RuntimeLightingTimeline, 2> runtimeTimelines;
        std::vector<led_replay::RuntimeLightingPoint> runtimeDifferences;
        bool success = false;
    };
    std::future<LoadResult> loading;
    std::atomic<bool> cancelLoading{false};
    std::atomic<std::uint64_t> loadingBytes{0};
    std::uint64_t displayedLoadingMiB = 0;
    void pollLoading();
    void stopLoading();
    bool playing = false;
    bool syncingCommands = false;
    std::vector<std::size_t> commandRows;
    std::size_t commandPageStart = 0;
    std::size_t commandPageCount() const;
    void changeCommandPage(bool next);
    void setCommandPage(std::size_t start);
    void updateCommandSelection(bool follow);
    void updateCommandPosition() const;
    led_replay::TrafficFilter trafficFilter = led_replay::TrafficFilter::All;
    bool highlightNoops = true;
    bool modeled = true;
    int reportMode = 0;
    std::wstring commandCoverage;
    void changeDisplay();
    void changeReport();
    void updateReport();
    void changeFilter();
    void changeNoopHighlight();
    void rebuildCommandRows();
    void followCommand(std::size_t row);
    std::size_t inspectedCursor = static_cast<std::size_t>(-1);
    void updateCommand();
    void selectCommand(std::size_t index);
    void back();
    void nextDifference();
    double speed = 1.0;
    ULONGLONG playbackStartedAt = 0;
    std::uint64_t playbackStartedOffset = 0;

    void loadPlayfield();
    void paintView(HDC device, const RECT &client) const;
    bool comparing() const;
    bool showingCurrent() const;
    RECT pane(bool current) const;
    RECT canvas(bool current) const;
    std::vector<light_view::Lamp> lamps(bool current) const;
    void updateSelection() const;
    void selectLamp(int x, int y);
    void pause();
    void play();
    void tick();
    void step();
    void restart();
    void finalState();
    void seek();
    void changeSource();
    void changeSpeed();
    void updatePlaybackView(bool repaint = true);
    void syncControls() const;

    ~Impl();
    std::wstring palette() const;
    void applyTheme();
    void togglePinned();
    void savePlacement() const;
    void setStatus(const std::wstring &text) const;
    HWND add(const wchar_t *className, const wchar_t *text, DWORD style,
             int id) const;
    void createControls();
    void createFixedFont();
    void layout() const;
    void choose();
    void analyze();
};

namespace detail {

inline constexpr wchar_t kClassName[] = L"KikiLedReplayWindow";
inline constexpr wchar_t kPlacementScope[] = L"global";
inline constexpr wchar_t kPlacementKey[] = L"LED Replay";
inline constexpr tool_placement::Defaults kPlacementDefaults{
    1280, 820, 960, 680, 10};
enum ControlId {
    IdChoose = 6700,
    IdAnalyze,
    IdPin,
    IdClose,
    IdPath,
    IdReport,
    IdStatus,
    IdSource,
    IdSpeed,
    IdPlay,
    IdStep,
    IdRestart,
    IdFinal,
    IdTimeline,
    IdTime,
    IdSelection,
    IdCapturedLabel,
    IdCurrentLabel,
    IdCommands,
    IdBack,
    IdDifference,
    IdCursor,
    IdFilter,
    IdNoopHighlight,
    IdPreviousPage,
    IdNextPage,
    IdDisplay,
    IdReportMode,
    IdFadeTrace,
    IdRuntimeA,
    IdRuntimeB,
    IdRuntimeNames,
};

inline constexpr std::array<int, 2> kHeaderControls{IdPin, IdClose};

int scaled(HWND window, int value);
std::wstring chooseLog(HWND owner, const std::wstring &initialDirectory);
std::wstring eventText(const led_replay::Event &event);
LRESULT CALLBACK procedure(HWND window, UINT message,
                           WPARAM wParam, LPARAM lParam);

}  // namespace detail
}  // namespace kiki::native::led_replay_window
