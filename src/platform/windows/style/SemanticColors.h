#pragma once

#include <windows.h>

namespace kiki::native::ui_style::color {

// Status roles stay recognizable across palettes. Use these for readiness,
// supported/unsupported downloads, installed media, and warning badges.
inline constexpr COLORREF pending = RGB(170, 170, 170);
inline constexpr COLORREF success = RGB(151, 239, 111);
inline constexpr COLORREF successFill = RGB(36, 83, 44);
inline constexpr COLORREF successEdge = RGB(198, 250, 170);
inline constexpr COLORREF warning = RGB(247, 207, 105);
inline constexpr COLORREF warningFill = RGB(91, 70, 27);
inline constexpr COLORREF danger = RGB(255, 105, 121);
inline constexpr COLORREF dangerFill = RGB(91, 36, 49);
inline constexpr COLORREF dangerStrong = RGB(205, 42, 61);
inline constexpr COLORREF dangerEdge = RGB(255, 112, 124);
inline constexpr COLORREF dangerText = RGB(255, 245, 247);

// Neutral shell surfaces and text are shared by startup, controls and embedded views.
inline constexpr COLORREF background = RGB(10, 9, 13);
inline constexpr COLORREF panel = RGB(20, 18, 25);
inline constexpr COLORREF field = RGB(27, 24, 33);
inline constexpr COLORREF canvas = RGB(17, 16, 23);
inline constexpr COLORREF card = RGB(24, 21, 30);
inline constexpr COLORREF text = RGB(243, 237, 248);
inline constexpr COLORREF muted = RGB(166, 154, 176);
inline constexpr COLORREF subdued = RGB(188, 181, 197);
inline constexpr COLORREF fieldText = RGB(237, 231, 242);
inline constexpr COLORREF accentText = RGB(247, 220, 107);
inline constexpr COLORREF link = RGB(47, 128, 237);

inline constexpr COLORREF primaryText = RGB(22, 13, 29);
inline constexpr COLORREF launchpadBackground = RGB(27, 8, 38);

// Blend endpoints, not literal UI foreground/background choices.
inline constexpr COLORREF black = RGB(0, 0, 0), white = RGB(255, 255, 255);

} // namespace kiki::native::ui_style::color
