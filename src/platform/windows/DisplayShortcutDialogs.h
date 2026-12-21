#pragma once
#include "platform/windows/DisplayControl.h"
#include "platform/windows/ConfiguredDisplayAction.h"
#include "platform/windows/DisplayScalingMath.h"
#include "platform/windows/dialogs/ChoiceDialog.h"

#include "platform/windows/dialogs/Notice.h"
#include <functional>
#include <vector>

namespace kiki::native::display_dialog {
using Report = std::function<void(const std::wstring &)>;

using kiki::native::display::Monitor;

inline std::wstring monitorTitle(const Monitor &monitor) {
    std::wstring title = monitor.friendlyName.empty() ? monitor.deviceName
                                                      : monitor.friendlyName;
    if (monitor.primary) title += L"  ·  primary";
    return title;
}

inline std::wstring monitorDetail(const Monitor &monitor) {
    std::wstring detail = std::to_wstring(monitor.widthPixels) + L" × " +
                          std::to_wstring(monitor.heightPixels) + L", " +
                          std::to_wstring(monitor.orientationDegrees) +
                          L"°";
    if (monitor.scalable)
        detail += L", scaled " + std::to_wstring(monitor.scalePercent) + L"%";
    return detail;
}

// The cabinet playfield is usually the primary display, so it is the
// default choice; every other active display is still offered.
inline const Monitor *chooseMonitor(DialogTheme theme,
                             const std::vector<Monitor> &monitors,
                             const std::wstring &windowTitle,
                             const std::wstring &instruction, HWND owner,
                             const std::wstring &preferredPath = {}) {
    std::vector<kiki::native::choice::Item> items;
    int defaultId = 0;
    for (size_t index = 0; index < monitors.size(); ++index) {
        const int id = static_cast<int>(index) + 1;
        items.push_back({id, monitorTitle(monitors[index]),
                         monitorDetail(monitors[index])});
        if (monitors[index].primary || !defaultId) defaultId = id;
    }
    for (size_t i = 0; i < monitors.size(); ++i)
        if (monitors[i].monitorPath == preferredPath) defaultId = static_cast<int>(i) + 1;
    const int chosen = kiki::native::choice::show(
        owner, windowTitle, instruction, L"", items, defaultId,
        theme);
    if (chosen <= 0 || static_cast<size_t>(chosen) > monitors.size())
        return nullptr;
    return &monitors[static_cast<size_t>(chosen - 1)];
}

inline bool loadMonitors(std::vector<Monitor> *monitors, HWND owner) {
    std::wstring error;
    if (kiki::native::display::enumerateMonitors(monitors, &error) &&
        !monitors->empty())
        return true;
    kiki::native::notice::show(
        owner,
        (L"Windows did not report any active displays." +
         (error.empty() ? std::wstring() : L"\r\n\r\n" + error)).c_str(),
        L"No displays found", MB_OK | MB_ICONWARNING);
    return false;
}

inline void rotatePlayfieldDisplay(DialogTheme theme, HWND owner, const Report &report) {
    std::vector<Monitor> monitors;
    if (!loadMonitors(&monitors, owner)) return;
    const Monitor *monitor = chooseMonitor(
        theme, monitors, L"Rotate a display",
        L"Which display should turn? A portrait playfield uses 90° or "
        L"270°.", owner);
    if (!monitor) return;
    const std::vector<kiki::native::choice::Item> orientations{
        {1, kiki::native::display_action::orientations[0], L"0°, the desktop default"},
        {2, kiki::native::display_action::orientations[1], L"90°, top of the picture at the left"},
        {3, kiki::native::display_action::orientations[2], L"180°"},
        {4, kiki::native::display_action::orientations[3], L"270°, top of the picture at the right"},
    };
    const int current = monitor->orientationDegrees / 90 + 1;
    const int chosen = kiki::native::choice::show(
        owner, L"Rotate " + monitorTitle(*monitor),
        L"Choose the orientation. Windows keeps it after a restart.", L"",
        orientations, current, theme);
    if (chosen <= 0) return;
    const int degrees = (chosen - 1) * 90;
    if (degrees == monitor->orientationDegrees) return;
    std::wstring error;
    kiki::native::display_action::Action action;
    action.behavior = kiki::native::display_action::Behavior::Set;
    action.monitorPath = monitor->monitorPath;
    action.first = degrees;
    if (!kiki::native::display::applyAction(action, &error)) {
        kiki::native::notice::show(
            owner,
            (L"Windows refused the rotation:\r\n\r\n" + error).c_str(),
            L"Display not rotated", MB_OK | MB_ICONERROR);
        return;
    }
    report(L"Rotated " + monitorTitle(*monitor) + L" to " +
                            std::to_wstring(degrees) + L"°.");
}

inline void changeDisplayScaling(DialogTheme theme, HWND owner, const Report &report) {
    std::vector<Monitor> monitors;
    if (!loadMonitors(&monitors, owner)) return;
    monitors.erase(std::remove_if(monitors.begin(), monitors.end(),
                                  [](const Monitor &monitor) {
                                      return !monitor.scalable;
                                  }),
                   monitors.end());
    if (monitors.empty()) {
        kiki::native::notice::show(
            owner,
            L"Windows did not expose scaling for any active display.",
            L"Scaling unavailable", MB_OK | MB_ICONWARNING);
        return;
    }
    const Monitor *monitor = chooseMonitor(
        theme, monitors, L"Change display scaling",
        L"Which display should change? Scaling changes apply at once and "
        L"stay after a restart.", owner);
    if (!monitor) return;
    std::vector<kiki::native::choice::Item> scales;
    int currentId = 0;
    for (unsigned percent : kiki::native::display::kScalePercentSteps) {
        if (percent < monitor->minimumPercent ||
            percent > monitor->maximumPercent)
            continue;
        const int id = static_cast<int>(percent);
        std::wstring detail;
        if (percent == monitor->recommendedPercent) detail = L"Recommended by Windows";
        if (percent == monitor->scalePercent) {
            detail = detail.empty() ? L"Current" : detail + L"  ·  current";
            currentId = id;
        }
        scales.push_back({id, std::to_wstring(percent) + L"%", detail});
    }
    const int chosen = kiki::native::choice::show(
        owner, L"Scale " + monitorTitle(*monitor),
        L"Choose the scaling percentage.", L"", scales, currentId,
        theme);
    if (chosen <= 0 || chosen == currentId) return;
    std::wstring error;
    kiki::native::display_action::Action action;
    action.kind = kiki::native::display_action::Kind::Scaling;
    action.behavior = kiki::native::display_action::Behavior::Set;
    action.monitorPath = monitor->monitorPath;
    action.first = chosen;
    if (!kiki::native::display::applyAction(action, &error)) {
        kiki::native::notice::show(
            owner,
            (L"Windows refused the scaling change:\r\n\r\n" + error).c_str(),
            L"Scaling not changed", MB_OK | MB_ICONERROR);
        return;
    }
    report(L"Scaled " + monitorTitle(*monitor) + L" to " +
                            std::to_wstring(chosen) + L"%.");
}

inline bool configure(DialogTheme theme, HWND owner, display_action::Action &result) {
    namespace behavior = kiki::native::display_action;
    auto action = result;
    const int selected = kiki::native::choice::show(owner, L"Display shortcut",
        L"What should this shortcut do?", behavior::summary(action),
        {{1, L"Ask each time", L"Choose a display and a value when the shortcut is pressed."},
         {2, L"Set a specific value", L"Always apply one orientation or scaling value to a saved display."},
         {3, L"Toggle between two values", L"Switch a saved display between your chosen values."}},
        static_cast<int>(action.behavior) + 1, theme);
    if (!selected) return false;
    action.behavior = selected == 3 ? behavior::Behavior::Toggle : selected == 2 ? behavior::Behavior::Set : behavior::Behavior::Ask;
    if (action.behavior != behavior::Behavior::Ask) {
        std::vector<Monitor> monitors;
        if (!loadMonitors(&monitors, owner)) return false;
        if (action.kind == behavior::Kind::Scaling)
            monitors.erase(std::remove_if(monitors.begin(), monitors.end(), [](const Monitor &monitor) { return !monitor.scalable; }), monitors.end());
        if (monitors.empty()) {
            notice::show(owner, L"Windows did not expose scaling for any active display.",
                         L"Scaling unavailable", MB_OK | MB_ICONWARNING);
            return false;
        }
        const auto *monitor = chooseMonitor(theme, monitors, L"Display shortcut", L"Which display should this shortcut control?", owner, action.monitorPath);
        if (!monitor) return false;
        if (monitor->monitorPath.empty()) {
            kiki::native::notice::show(owner, L"Windows did not provide a persistent identity for this display.",
                L"Display cannot be remembered", MB_OK | MB_ICONWARNING);
            return false;
        }
        action.monitorPath = monitor->monitorPath;
        action.monitorName = monitorTitle(*monitor);
        const auto chooseValue = [&](bool second) {
            std::vector<kiki::native::choice::Item> values;
            if (action.kind == behavior::Kind::Rotation) {
                for (int value : {0, 90, 180, 270})
                    if (!second || value != action.first) values.push_back({value + 1, behavior::valueLabel(action.kind, value), L""});
            } else {
                for (unsigned value : kiki::native::display::kScalePercentSteps)
                    if (value >= monitor->minimumPercent && value <= monitor->maximumPercent && (!second || int(value) != action.first))
                        values.push_back({int(value) + 1, behavior::valueLabel(action.kind, value), L""});
            }
            const auto instruction = second ? L"Choose the second value" : action.behavior == behavior::Behavior::Set ? L"Choose the value to apply" : L"Choose the first value";
            return kiki::native::choice::show(owner, L"Display shortcut", instruction, action.monitorName,
                values, (second ? action.second : action.first) + 1, theme) - 1;
        };
        const int first = chooseValue(false);
        if (first < 0) return false;
        action.first = first;
        if (action.behavior == behavior::Behavior::Toggle) {
            const int second = chooseValue(true);
            if (second < 0) return false;
            action.second = second;
        }
    }
    const int save = kiki::native::choice::show(owner, L"Display shortcut", L"Save this shortcut behavior?",
        behavior::summary(action) + (action.behavior == behavior::Behavior::Toggle ?
            L"\r\nIf Windows is at another value, the next press selects your first value." : L""),
        {{1, L"Save action", L"Save the behavior. The display changes only when you run or test it."}}, 1, theme);
    if (save != 1) return false;
    result = std::move(action);
    return true;
}
} // namespace kiki::native::display_dialog
