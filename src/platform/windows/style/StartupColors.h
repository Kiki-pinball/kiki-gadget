#pragma once
#include <windows.h>

// Match the VPX plugin's startup banner across Gadget palettes.
namespace kiki::native::ui_style::startup_indicator {
inline constexpr COLORREF background = RGB(12, 12, 12);
inline constexpr COLORREF edge = RGB(240, 180, 45);
inline constexpr COLORREF text = RGB(245, 245, 245);
}
