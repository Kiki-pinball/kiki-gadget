#pragma once
#include <windows.h>
#include <commctrl.h>

namespace kiki::native::owner_draw_button {
inline LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM wParam,
                                  LPARAM lParam, UINT_PTR id, DWORD_PTR hideMouseFocus) {
    if (hideMouseFocus && (message == WM_LBUTTONDOWN || message == WM_KEYDOWN)) {
        // Keep focus ownership for Space/Tab, but show the cue only for keyboard use.
        SendMessageW(GetAncestor(window, GA_ROOT), WM_CHANGEUISTATE,
            MAKEWPARAM(message == WM_LBUTTONDOWN ? UIS_SET : UIS_CLEAR, UISF_HIDEFOCUS), 0);
    }
    // Native BUTTON erases even BS_OWNERDRAW controls with COLOR_BTNFACE.
    // Keep the previous frame until WM_DRAWITEM supplies the complete paint.
    if (message == WM_ERASEBKGND) return 1;
    if (message == WM_NCDESTROY) RemoveWindowSubclass(window, procedure, id);
    return DefSubclassProc(window, message, wParam, lParam);
}

inline bool focusVisible(const DRAWITEMSTRUCT &item) {
    return (item.itemState & ODS_FOCUS) && !(item.itemState & ODS_NOFOCUSRECT) &&
        !(SendMessageW(item.hwndItem, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS);
}

inline void apply(HWND button, bool hideMouseFocus = false) {
    if (button && (GetWindowLongPtrW(button, GWL_STYLE) & BS_TYPEMASK) == BS_OWNERDRAW)
        SetWindowSubclass(button, procedure, 1, hideMouseFocus);
}
} // namespace kiki::native::owner_draw_button
