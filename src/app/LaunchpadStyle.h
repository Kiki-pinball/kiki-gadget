#pragma once

#include "KikiGadgetOperations.h"
#include "platform/windows/style/SurfaceStyle.h"

namespace kiki::gadget_app {

inline constexpr wchar_t kButtonHover[] = L"Kiki.Launchpad.Hover";

inline native::ui_style::surface_style::Colors launchpadColors(const AppState *state) {
    return native::ui_style::surface_style::colors(native::tool_theme::forPalette(
        state ? state->workbench.launchpadPalette : L"purple"));
}

inline void applyLibraryPalette(AppState *state) {
    const auto c = launchpadColors(state);
    state->achievements.setPalette({c.bottom, c.group, c.line, c.accent, c.text, c.muted}, c.top);
    state->notifications.setPalette(state->workbench.launchpadPalette);
}

}  // namespace kiki::gadget_app
