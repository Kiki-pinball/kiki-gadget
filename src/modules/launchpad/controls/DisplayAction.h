#pragma once

#include <array>
#include <string>
#include <string_view>

namespace kiki::native::display_action {
enum class Kind { Rotation, Scaling };
enum class Behavior { Ask, Set, Toggle };
struct Action {
    Kind kind = Kind::Rotation;
    Behavior behavior = Behavior::Ask;
    std::wstring monitorPath;
    std::wstring monitorName;
    int first = 0;
    int second = 90;
};
inline constexpr std::array<const wchar_t *, 4> orientations{
    L"Landscape (0°)", L"Portrait (90°)", L"Landscape flipped (180°)", L"Portrait flipped (270°)"};
inline const wchar_t *storedBehavior(Behavior behavior) {
    return behavior == Behavior::Set ? L"set" : behavior == Behavior::Toggle ? L"toggle" : L"ask";
}
inline Behavior parseBehavior(std::wstring_view text) {
    return text == L"set" ? Behavior::Set : text == L"toggle" ? Behavior::Toggle : Behavior::Ask;
}
inline Action defaultForBinding(size_t index) {
    Action result;
    if (index == 4 || index == 6) { result.kind = Kind::Scaling; result.first = 100; result.second = 200; }
    if (index >= 6) result.behavior = Behavior::Toggle;
    return result;
}
inline bool validOrientation(int value) { return value >= 0 && value <= 270 && value % 90 == 0; }
inline int targetValue(const Action &action, int current) {
    return action.behavior == Behavior::Toggle && current == action.first ? action.second : action.first;
}
inline std::wstring valueLabel(Kind kind, int value) {
    if (kind == Kind::Rotation && validOrientation(value)) return orientations[value / 90];
    return std::to_wstring(value) + (kind == Kind::Scaling ? L"%" : L"°");
}
inline std::wstring summary(const Action &action) {
    if (action.behavior == Behavior::Ask) return L"Choose display and value each time";
    const auto name = !action.monitorName.empty() ? action.monitorName :
        action.monitorPath.empty() ? L"No display selected" : L"Saved display";
    return std::wstring(name) + L" — " + valueLabel(action.kind, action.first) +
        (action.behavior == Behavior::Toggle ? L" ↔ " + valueLabel(action.kind, action.second) : L"");
}
}  // namespace kiki::native::display_action
