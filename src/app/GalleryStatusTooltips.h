#pragma once

#include <windows.h>
#include <commctrl.h>
#include <cwchar>

namespace kiki::gadget_app::gallery_status_tooltips {
// Configuration-corner tools use index + 1. Keep the two status tools in a
// separate ID range so they cannot overlap those tools during a library rebuild.
inline UINT_PTR id(size_t index, bool rom) { return 0x10000 + index * 2 + (rom ? 0 : 1); }

inline void remove(HWND tooltip, HWND gallery, size_t index, bool rom) {
    TOOLINFOW tool{};
    tool.cbSize = sizeof(tool);
    tool.hwnd = gallery;
    tool.uId = id(index, rom);
    SendMessageW(tooltip, TTM_DELTOOLW, 0, reinterpret_cast<LPARAM>(&tool));
}

// Called with the actual painted icon rectangle, for both compact and full
// cards. Text must have static lifetime, as required by the tooltip control.
inline void update(HWND tooltip, HWND gallery, size_t index, bool rom,
                   const RECT &icon, const wchar_t *text) {
    if (!tooltip) return;
    RECT client{}, visible{};
    GetClientRect(gallery, &client);
    if (!text || !IntersectRect(&visible, &icon, &client)) {
        remove(tooltip, gallery, index, rom);
        return;
    }
    TOOLINFOW tool{};
    tool.cbSize = sizeof(tool);
    tool.hwnd = gallery;
    tool.uId = id(index, rom);
    wchar_t previousText[512]{};
    tool.lpszText = previousText;
    const bool exists = SendMessageW(tooltip, TTM_GETTOOLINFOW, 0,
                                     reinterpret_cast<LPARAM>(&tool)) != 0;
    const bool moved = !EqualRect(&tool.rect, &visible);
    const bool changed = std::wcscmp(tool.lpszText, text) != 0;
    tool.uFlags = TTF_SUBCLASS;
    tool.rect = visible;
    tool.lpszText = const_cast<wchar_t *>(text);
    if (!exists) {
        SendMessageW(tooltip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tool));
    } else {
        if (moved) SendMessageW(tooltip, TTM_NEWTOOLRECTW, 0, reinterpret_cast<LPARAM>(&tool));
        if (changed) SendMessageW(tooltip, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&tool));
    }
}
} // namespace kiki::gadget_app::gallery_status_tooltips
