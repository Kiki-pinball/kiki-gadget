#pragma once
#include <algorithm>
#include <cstdint>
#include <string_view>

namespace kiki::native {
// D&D LE 1.11.0 service model (guidance/topics/dnd-virtual-topper.md).
// Motor 403 supplies signed drive. One millisecond moves four thousandths
// of the distance from the closed contact to either end stop.
struct DndTopperMotor {
    static bool supported(std::wstring_view profile, bool fitted) {
        return fitted && profile == L"DUNGEONS_AND_DRAGONS_LE/1.11.0";
    }
    int position = 0, demand = 0;
    unsigned hold = 60;
    std::uint64_t last = 0;
    int endpoint() const {
        return position == 1000 ? 1 : position == -1000 ? 2 : position == 0 ? 0 : -1;
    }
    void advance(std::uint64_t now, bool paused) {
        const auto dt = now > last ? now - last : 0;
        last = now;
        if (paused || !dt) return;
        const auto elapsed = unsigned(std::min<std::uint64_t>(50, dt));
        if (hold > elapsed) { hold -= elapsed; return; }
        hold = 0;
        const int previous = position;
        position = std::clamp(position + ((demand > 0) - (demand < 0)) * int(elapsed) * 4, -1000, 1000);
        if (previous && previous * position <= 0) {
            position = 0;
            hold = 60;
        }
    }
};
} // namespace kiki::native
