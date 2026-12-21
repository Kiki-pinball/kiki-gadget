#pragma once

#include "LiveLogWindow.h"

#include "../logs/FileTail.h"
#include "modules/workspace/shell/ToolWindowChrome.h"
#include "modules/workspace/shell/ToolWindowPlacement.h"

#include <array>

namespace kiki::native::live_log {

inline constexpr wchar_t kWindowClassName[] = L"KikiLiveLogWindow";
inline constexpr UINT_PTR kRefreshTimer = 1;
inline constexpr wchar_t kPlacementScope[] = L"global";
inline constexpr wchar_t kPlacementKey[] = L"Live Log";
inline constexpr tool_placement::Defaults kPlacementDefaults{
    1040, 720, 720, 520, 11};

enum ControlId {
    IdChoose = 6800,
    IdPause,
    IdClear,
    IdPin,
    IdClose,
    IdPath,
    IdText,
    IdStatus,
};

inline constexpr std::array<int, 2> kHeaderControls{IdPin, IdClose};

struct Window::Impl {
    HINSTANCE instance = nullptr;
    HWND window = nullptr;
    const PortablePaths *paths = nullptr;
    workbench::Settings *settings = nullptr;
    tool_chrome::ThemeBrushes brushes;
    HFONT fixedFont = nullptr;
    bool pinPreferenceExplicit = false;
    std::wstring logPath;
    file_tail::Reader reader;
    bool paused = false;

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
    void replaceText(const std::string &bytes) const;
    void appendText(const std::string &bytes) const;
    void poll();
    void choose();
};

LRESULT CALLBACK windowProcedure(HWND window, UINT message, WPARAM wParam,
                                 LPARAM lParam);

}  // namespace kiki::native::live_log
