#pragma once
#include "BackglassWindow.h"
#include "platform/windows/DpiScaling.h"
namespace kiki::native::backglass {
dpi_scaling::Bounds signInBounds(HWND window);
void layoutMediaWindow(HWND window, MediaKind kind, bool signInVisible, bool sharedAccess = false);
}
