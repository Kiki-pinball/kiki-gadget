#pragma once

#include "modules/workspace/shell/ToolWindowChrome.h"

namespace kiki::native::ic_player_window {

inline constexpr wchar_t kRuntimeOptionLabel[] = L"Enable local Insider Connected for games";

inline void syncRuntimeOption(HWND checkbox, HWND warning, bool enabled, bool overridden) {
    // The workspace polls even while idle. Compare the actual controls so a
    // failed save can undo a native click, and external changes still appear.
    const auto desired = enabled ? BST_CHECKED : BST_UNCHECKED;
    if (checkbox && SendMessageW(checkbox, BM_GETCHECK, 0, 0) != desired)
        SendMessageW(checkbox, BM_SETCHECK, desired, 0);
    tool_chrome::setTextIfChanged(warning, overridden
        ? L"This game overrides the global setting. Use Game startup settings to change it."
        : L"");
}

}  // namespace kiki::native::ic_player_window
