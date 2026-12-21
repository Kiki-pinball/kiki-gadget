#pragma once

#include <windows.h>
#include "../style/Palette.h"

namespace kiki::native::text_input_style {

// Native input, selection, password behavior and accessibility are preserved.
// Repeated application is safe; resize/font/DPI messages refresh the geometry.
void apply(HWND control);
// Replaces vertical chrome only; requested horizontal navigation is retained.
void useSlimScrollBar(HWND control);
void setTheme(HWND control, const tool_theme::Theme &theme);
// Extra logical pixels for an inline action; retained across font/DPI refreshes.
void reserveTrailingSpace(HWND control, int logicalPixels);
int fontHeight(HWND control);
void place(HWND control, int x, int y, int width, int height);
void applyToEditableComboBox(HWND comboBox);

}  // namespace kiki::native::text_input_style
