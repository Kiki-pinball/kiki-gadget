#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "ToolWindowPlacement.h"

#include "ToolWindowChrome.h"
#include "modules/game_library/workbench/Workbench.h"

#include <algorithm>

namespace kiki::native::tool_placement {

bool restore(HWND window, const PortablePaths &paths,
             std::wstring_view scope, std::wstring_view key,
             const Defaults &defaults, bool preferAlwaysOnTop,
             bool *pinPreferenceExplicit) {
    workbench::WindowPlacement saved;
    workbench::loadWindowPlacement(paths, scope, key, &saved, nullptr);
    if (!saved.valid) return false;
    if (pinPreferenceExplicit)
        *pinPreferenceExplicit = saved.pinPreferenceExplicit;
    RECT proposed{saved.x, saved.y, saved.x + saved.width,
                  saved.y + saved.height};
    if (!MonitorFromRect(&proposed, MONITOR_DEFAULTTONULL)) return false;
    const bool pinned = detail::restoredPinnedState(
        preferAlwaysOnTop, saved.pinPreferenceExplicit, saved.alwaysOnTop);
    SetWindowPos(window, pinned ? HWND_TOPMOST : HWND_NOTOPMOST,
                 saved.x, saved.y,
                 std::max(saved.width,
                          tool_chrome::scaled(window, defaults.minimumWidth)),
                 std::max(saved.height,
                          tool_chrome::scaled(window, defaults.minimumHeight)),
                 SWP_NOACTIVATE);
    if (saved.maximized && defaults.restoreMaximized) ShowWindow(window, SW_MAXIMIZE);
    return true;
}

void placeDefault(HWND window, const Defaults &defaults) {
    const int offset = tool_chrome::scaled(window, 80 + defaults.cascade * 34);
    int x = offset;
    int y = offset;
    int width = tool_chrome::scaled(window, defaults.width);
    int height = tool_chrome::scaled(window, defaults.height);
    /* Deep cascade slots and large defaults can run past a small or
     * high-DPI display; keep the first placement fully on screen. */
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    const POINT anchor{x, y};
    if (GetMonitorInfoW(MonitorFromPoint(anchor, MONITOR_DEFAULTTONEAREST),
                        &monitor)) {
        const RECT &area = monitor.rcWork;
        width = std::min<int>(width, area.right - area.left);
        height = std::min<int>(height, area.bottom - area.top);
        x = std::max<int>(area.left, std::min<int>(x, area.right - width));
        y = std::max<int>(area.top, std::min<int>(y, area.bottom - height));
    }
    SetWindowPos(window, nullptr, x, y, width, height,
                 SWP_NOACTIVATE | SWP_NOZORDER);
}

void apply(HWND window, const PortablePaths &paths, std::wstring_view scope,
           std::wstring_view key, const Defaults &defaults,
           bool preferAlwaysOnTop, bool *pinPreferenceExplicit) {
    if (!restore(window, paths, scope, key, defaults, preferAlwaysOnTop,
                 pinPreferenceExplicit))
        placeDefault(window, defaults);
}

void save(HWND window, const PortablePaths &paths, std::wstring_view scope,
          std::wstring_view key, bool pinPreferenceExplicit) {
    if (!window) return;
    WINDOWPLACEMENT placement{};
    placement.length = sizeof(placement);
    if (!GetWindowPlacement(window, &placement)) return;
    workbench::WindowPlacement saved;
    saved.x = placement.rcNormalPosition.left;
    saved.y = placement.rcNormalPosition.top;
    saved.width = placement.rcNormalPosition.right -
                  placement.rcNormalPosition.left;
    saved.height = placement.rcNormalPosition.bottom -
                   placement.rcNormalPosition.top;
    saved.valid = saved.width >= 160 && saved.height >= 120;
    saved.maximized = placement.showCmd == SW_SHOWMAXIMIZED;
    saved.alwaysOnTop = tool_chrome::pinned(window);
    saved.pinPreferenceExplicit = pinPreferenceExplicit;
    workbench::saveWindowPlacement(paths, scope, key, saved, nullptr);
}

}  // namespace kiki::native::tool_placement
