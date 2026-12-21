#pragma once
#include "platform/windows/style/StartupColors.h"
#include "platform/windows/style/Style.h"
#include <algorithm>
#include <cwchar>

namespace kiki::native::workspace {

// Platform-neutral host presentation. Never modifies runtime or guest pixels.
inline bool paintStatusBanner(HDC device, const RECT &frame, const wchar_t *text, bool centered = false) {
    const int width = frame.right - frame.left, height = frame.bottom - frame.top;
    if (!text || !*text || width < 192 || height < 32) return false;
    const int length = static_cast<int>(std::wcslen(text));
    const int scale = std::max(1, std::min({4, width / (length * 6 + 8), height / 16}));
    const int boxWidth = (length * 6 + 6) * scale, boxHeight = 13 * scale;
    RECT box{frame.left + (width - boxWidth) / 2, frame.bottom - boxHeight - scale,
             frame.left + (width + boxWidth) / 2, frame.bottom - scale};
    if (centered) {
        box.top = frame.top + (height - boxHeight) / 2;
        box.bottom = box.top + boxHeight;
    }
    const int saved = SaveDC(device);
    if (!saved) return false;
    HBRUSH background = CreateSolidBrush(ui_style::startup_indicator::background);
    HBRUSH edge = CreateSolidBrush(ui_style::startup_indicator::edge);
    FillRect(device, &box, background);
    RECT line = box; line.bottom = line.top + scale;
    FillRect(device, &line, edge);
    HFONT font = ui_style::createPixelFont(-10 * scale, FW_SEMIBOLD);
    if (font) SelectObject(device, font);
    // DrawText positions from the top of the box. FLTK uses a baseline
    // origin instead, which can clip every glyph out of a short banner.
    SetTextAlign(device, TA_LEFT | TA_TOP | TA_NOUPDATECP);
    SetBkMode(device, TRANSPARENT);
    SetTextColor(device, ui_style::startup_indicator::text);
    DrawTextW(device, text, -1, &box, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    RestoreDC(device, saved);
    if (font) DeleteObject(font);
    DeleteObject(edge); DeleteObject(background);
    return true;
}

inline bool paintLoadingBanner(HDC device, const RECT &frame) {
    return paintStatusBanner(device, frame, L"LOADING - PLEASE WAIT", true);
}

} // namespace kiki::native::workspace
