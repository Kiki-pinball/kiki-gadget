#pragma once
#include <cstdint>
#include <map>
#include <vector>

namespace kiki::native::led_replay {
struct Event;
// Mirrors Kiki's established linear output model, not unknown firmware effects.
class FadeModel {
public:
    struct Transition {
        int start = 0, target = 0, fade = 0, count = 0;
        std::uint64_t at = 0, duration = 0;
        bool startKnown = false, timingKnown = false, metadataKnown = false;
        bool known(std::uint64_t now) const;
        int level(std::uint64_t now) const;
    };
    void apply(const std::vector<Event> &events, std::uint64_t at, bool timed);
    void invalidate();
    const Transition *find(int slot, int index) const;
    bool active(std::uint64_t at) const;
    std::uint64_t end() const;
private:
    std::map<std::pair<int, int>, Transition> transitions_;
};
} // namespace kiki::native::led_replay
