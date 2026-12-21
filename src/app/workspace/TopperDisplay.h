#pragma once

namespace kiki::native::workspace {
enum class DisplayAction { ShowTopper, ScreenOnly, HideTopper, HideScreen };

constexpr DisplayAction topperAction(bool visible, bool venom, bool bare) {
    if (!visible) return DisplayAction::ShowTopper;
    if (!venom) return DisplayAction::HideTopper;
    return bare ? DisplayAction::HideScreen : DisplayAction::ScreenOnly;
}

constexpr const wchar_t *actionLabel(DisplayAction action) {
    switch (action) {
        case DisplayAction::ShowTopper: return L"Show Topper";
        case DisplayAction::HideTopper: return L"Hide Topper";
        case DisplayAction::ScreenOnly: return L"Screen Only";
        case DisplayAction::HideScreen: return L"Hide Screen";
    }
    return L"";
}
} // namespace kiki::native::workspace
