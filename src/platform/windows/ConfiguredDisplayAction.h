#pragma once
#include "DisplayTarget.h"
#include "DisplayScalingMath.h"
#include "modules/launchpad/controls/DisplayAction.h"
#include <algorithm>

namespace kiki::native::display {
inline bool validActionValue(const display_action::Action &action, int value, const Monitor &monitor) {
    if (action.kind == display_action::Kind::Rotation) return display_action::validOrientation(value);
    return monitor.scalable && monitor.scalePercent && value >= static_cast<int>(monitor.minimumPercent) &&
        value <= static_cast<int>(monitor.maximumPercent) &&
        std::find(std::begin(kScalePercentSteps), std::end(kScalePercentSteps), value) != std::end(kScalePercentSteps);
}
inline bool applyAction(const display_action::Action &action, std::wstring *error) {
    const auto fail = [&](const wchar_t *message) { if (error) *error = message; return false; };
    if (action.behavior == display_action::Behavior::Ask)
        return fail(L"Choose a display and value first.");
    if (action.monitorPath.empty()) return fail(L"Configure a display for this shortcut in Options > Keybindings.");
    std::vector<Monitor> monitors;
    if (!enumerateMonitors(&monitors, error)) return false;
    const auto *monitor = resolveMonitor(monitors, action.monitorPath);
    if (!monitor) return fail(L"The saved display is disconnected or ambiguous. Reconnect it or configure this shortcut in Options > Keybindings.");
    if (!validActionValue(action, action.first, *monitor) ||
        (action.behavior == display_action::Behavior::Toggle &&
         (!validActionValue(action, action.second, *monitor) || action.first == action.second)))
        return fail(L"The saved display values are unavailable. Configure this shortcut in Options > Keybindings.");
    const auto current = action.kind == display_action::Kind::Rotation ? monitor->orientationDegrees :
        static_cast<int>(monitor->scalePercent);
    const auto target = display_action::targetValue(action, current);
    return action.kind == display_action::Kind::Rotation ? setOrientation(monitor->deviceName, target, error) :
        setScalePercent(*monitor, target, error);
}
}  // namespace kiki::native::display
