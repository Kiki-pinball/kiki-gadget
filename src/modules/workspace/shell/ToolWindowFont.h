#pragma once

#include "platform/windows/style/Style.h"

namespace kiki::native::tool_chrome {

/* Nine-point Segoe UI is the native control-font fallback. Keep this pure so
 * the DPI contract can be checked without creating a window. */
inline int fallbackUiFontHeightForDpi(unsigned dpi) {
    return dpi_scaling::fontHeight(dpi, ui_style::font::controlPoints);
}

}  // namespace kiki::native::tool_chrome
