#pragma once

#include "InsiderConnectedWindow.h"
#include "InsiderConnectedFeed.h"

#include "../ic_player/IcPlayerWindow.h"
#include "modules/workspace/shell/ToolWindowChrome.h"
#include "modules/workspace/shell/ToolWindowPlacement.h"

#include <array>
#include <utility>
#include <vector>

namespace kiki::native::insider_connected {

inline constexpr wchar_t kWindowClassName[] = L"KikiInsiderConnectedWindow";
inline constexpr wchar_t kPlacementScope[] = L"global";
inline constexpr wchar_t kPlacementKey[] = L"insider-connected";
inline constexpr tool_placement::Defaults kPlacementDefaults{
    1080, 760, 720, 440, 9};
inline constexpr UINT_PTR kRefreshTimer = 1;
inline constexpr UINT kRefreshMilliseconds = 750;

enum ControlId {
    IdPin = 6600,
    IdClose,
    IdRefresh,
    IdClear,
    IdExport,
    IdEvents,
    IdDetail,
    IdNotice,
    IdStatus,
};

inline constexpr std::array<int, 2> kHeaderControls{IdPin, IdClose};
/* Action row buttons with their logical widths, laid out left to right. */
inline constexpr std::array<std::pair<int, int>, 3> kActions{{
    {IdRefresh, 92}, {IdClear, 104}, {IdExport, 132}}};

struct Monitor::Impl {
    HINSTANCE instance = nullptr;
    HWND window = nullptr;
    advanced_session::Session *session = nullptr;
    const PortablePaths *paths = nullptr;
    workbench::Settings *settings = nullptr;
    tool_chrome::ThemeBrushes brushes;
    HFONT fixedFont = nullptr;
    bool pinPreferenceExplicit = false;
    Feed feed;
    advanced_session::Mode observedMode = advanced_session::Mode::None;

    ~Impl();
    std::wstring palette() const;
    bool pinByDefault() const;
    void applyTheme();
    void setStatus(const std::wstring &text) const;
    HWND add(const wchar_t *className, const wchar_t *text, DWORD style,
             int id) const;
    void createControls();
    void createFixedFont();
    void layout() const;
    void togglePinned();
    void savePlacement() const;
    void clearView();
    void exportCapture();
    void appendRows(const std::vector<RuntimeIcEvent> &next);
    void showDetail(int index) const;
    void refreshData(bool force = false);
    void showMonitor();
};

LRESULT CALLBACK windowProcedure(HWND window, UINT message, WPARAM wParam,
                                 LPARAM lParam);

}  // namespace kiki::native::insider_connected
