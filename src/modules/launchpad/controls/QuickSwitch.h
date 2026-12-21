#pragma once

#include <optional>
#include <string>
#include <vector>

namespace kiki::native::quick_switch {

enum class Action {
    Start,
    Coin,
    ServiceSelect,
    ServiceBack,
    ServiceMinus,
    ServicePlus,
    LeftFlipper,
    RightFlipper,
    ActionButton,
};

struct Candidate {
    std::wstring manualId;
    std::wstring name;
};

struct Resolution {
    std::wstring manualId;
    std::wstring name;
};

std::optional<Resolution> resolve(
    Action action, const std::vector<Candidate> &candidates);
const wchar_t *actionName(Action action);

// The caller limits this shortcut to the focused local ROM display. Never
// reinterpret typing in a tool, a modified key, or Windows key repeat.
inline std::optional<Action> displayKeyAction(unsigned key, bool repeated, bool modified) {
    if (key == '1' && !repeated && !modified) return Action::Start;
    return {};
}

}  // namespace kiki::native::quick_switch
