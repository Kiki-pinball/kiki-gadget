#pragma once

#include "LaunchpadStyle.h"
#include "platform/windows/style/Surface2D.h"

namespace kiki::gadget_app {
struct ShellPaintContext {
    AppState *state = nullptr;
    native::ui_style::Surface2D &surface;
    native::ui_style::surface_style::Colors colors{};
    float logicalWidth = 0.0f;
    float logicalHeight = 0.0f;
};
void paintLaunchpadShell(ShellPaintContext *paint);
}  // namespace kiki::gadget_app
