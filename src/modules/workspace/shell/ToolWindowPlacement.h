#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "platform/windows/PortableEnvironment.h"

#include <string_view>

/* Remembers where each tool window was last left, keyed by scope and window
 * name in the shared workbench placement store. */
namespace kiki::native::tool_placement {

namespace detail {

/* A remembered pin only wins after the user explicitly chose it. Older
 * placements may contain a topmost bit inherited from a former blanket
 * default, so an implicit value must follow the current window default. */
constexpr bool restoredPinnedState(bool preferAlwaysOnTop,
                                   bool pinPreferenceExplicit,
                                   bool savedAlwaysOnTop) {
    return pinPreferenceExplicit ? savedAlwaysOnTop : preferAlwaysOnTop;
}

}  // namespace detail

struct Defaults {
    int width = 720;
    int height = 440;
    int minimumWidth = 420;
    int minimumHeight = 280;
    /* Cascade step so windows opened for the first time do not stack. */
    int cascade = 0;
    // SW_MAXIMIZE also shows and activates a hidden window.
    bool restoreMaximized = true;
};

/* Restores the saved placement when it still lands on a monitor. Returns
 * false when nothing usable was saved. preferAlwaysOnTop pins the window
 * unless the user made an explicit pin choice earlier; that choice is
 * reported back through pinPreferenceExplicit. */
bool restore(HWND window, const PortablePaths &paths,
             std::wstring_view scope, std::wstring_view key,
             const Defaults &defaults, bool preferAlwaysOnTop,
             bool *pinPreferenceExplicit);
void placeDefault(HWND window, const Defaults &defaults);
void apply(HWND window, const PortablePaths &paths, std::wstring_view scope,
           std::wstring_view key, const Defaults &defaults,
           bool preferAlwaysOnTop, bool *pinPreferenceExplicit);
void save(HWND window, const PortablePaths &paths, std::wstring_view scope,
          std::wstring_view key, bool pinPreferenceExplicit);

}  // namespace kiki::native::tool_placement
