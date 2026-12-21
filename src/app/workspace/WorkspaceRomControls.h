#pragma once

#include "WorkspaceWindowIds.h"
#include "modules/launchpad/controls/QuickSwitch.h"
#include <algorithm>
#include <array>

namespace kiki::native::workspace::rom_controls {
using Action = quick_switch::Action;
struct Button { int id; Action action; const wchar_t *label, *compact; int width; };
inline constexpr std::array<Button, 9> buttons{{
    {IdBack, Action::ServiceBack, L"Back", L"Back", 66},
    {IdMinus, Action::ServiceMinus, L"Service -", L"-", 82},
    {IdPlus, Action::ServicePlus, L"Service +", L"+", 82},
    {IdService, Action::ServiceSelect, L"Select", L"Select", 66},
    {IdLeft, Action::LeftFlipper, L"Left flipper", L"Left", 126},
    {IdAction, Action::ActionButton, L"Action", L"Action", 100},
    {IdRight, Action::RightFlipper, L"Right flipper", L"Right", 126},
    {IdCoin, Action::Coin, L"Coin", L"Coin", 92},
    {IdStart, Action::Start, L"Start", L"Start", 108},
}};
constexpr bool available(bool local, bool vpx) { return local && !vpx; }
struct Cell { int x, y, width, height; };
constexpr int height(int width) { return width < 860 ? 100 : 60; }
constexpr Cell cell(int width, int i) {
    const bool split = width < 860;
    const int begin = split && i >= 4 ? 4 : 0;
    const int end = split && i < 4 ? 4 : 9;
    const int gap = width < 500 ? 4 : 7;
    const int span = std::min(width - 2 * gap, 1120);
    const int usable = span - (end - begin - 1) * gap;
    int total = 0, before = 0;
    for (int j = begin; j < end; ++j) {
        total += buttons[j].width;
        if (j < i) before += buttons[j].width;
    }
    const int left = before * usable / total;
    return {(width - span) / 2 + (i - begin) * gap + left,
            split ? (i < 4 ? 8 : 53) : 10,
            (before + buttons[i].width) * usable / total - left, split ? 38 : 40};
}
}
