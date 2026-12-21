#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace kiki::native::tool_keyboard {

/* Independent tool windows share the main message loop. Route Tab to the
 * control's own window; Windows supplies order, Shift+Tab and tab-stop
 * filtering, and respects controls that request Tab via WM_GETDLGCODE. */
inline bool translateTabNavigation(MSG *message) {
    if (!message || message->message != WM_KEYDOWN ||
        message->wParam != VK_TAB || !message->hwnd)
        return false;
    const HWND root = GetAncestor(message->hwnd, GA_ROOT);
    return root && IsDialogMessageW(root, message);
}

}  // namespace kiki::native::tool_keyboard
