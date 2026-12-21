#include "LedFadeModel.h"
#include "LedReplay.h"
#include <kiki/kiki_runtime.h>
#include <algorithm>

namespace kiki::native::led_replay {
bool FadeModel::Transition::known(std::uint64_t now) const {
    return timingKnown && (startKnown || (now >= at && now - at >= duration));
}
int FadeModel::Transition::level(std::uint64_t now) const {
    if (!known(now) || !duration || (now >= at && now - at >= duration)) return target;
    if (now <= at) return start;
    return start + static_cast<int>((std::int64_t(target - start) * static_cast<std::int64_t>(now - at)) / static_cast<std::int64_t>(duration));
}
void FadeModel::apply(const std::vector<Event> &events, std::uint64_t at, bool timed) {
    for (const auto &e : events) {
        if (e.kind != 1) continue;
        auto key = std::make_pair(e.slot, e.index);
        const auto old = transitions_.find(key);
        const int target = std::clamp(e.level, 0, 255);
        // Only settled repeats are redundant. An active repeat retimes the
        // remaining distance, as the current runtime does for lamps and GI.
        if (old != transitions_.end() && old->second.timingKnown && e.fadeKnown &&
            old->second.metadataKnown && old->second.target == target &&
            old->second.fade == e.fade && old->second.count == e.fadeTime &&
            old->second.known(at) &&
            (!old->second.duration || old->second.start == old->second.target ||
             (at >= old->second.at && at - old->second.at >= old->second.duration))) continue;
        Transition t;
        t.target = target; t.at = at; t.fade = e.fade; t.count = e.fadeTime;
        t.metadataKnown = e.fadeKnown;
        const bool fading = e.fade != 0 && e.fadeTime > 0;
        t.timingKnown = e.fadeKnown && (!fading || timed);
        t.duration = t.timingKnown && fading ? std::uint64_t(e.fadeTime) * KIKI_LAMP_FADE_MS_PER_COUNT : 0;
        t.startKnown = old != transitions_.end() && old->second.known(at);
        t.start = t.startKnown ? old->second.level(at) : target;
        transitions_[key] = t;
    }
}
void FadeModel::invalidate() {
    for (auto &[key, t] : transitions_) { (void)key; t.timingKnown = false; t.startKnown = false; }
}
const FadeModel::Transition *FadeModel::find(int slot, int index) const {
    const auto found = transitions_.find({slot, index});
    return found == transitions_.end() ? nullptr : &found->second;
}
bool FadeModel::active(std::uint64_t at) const {
    for (const auto &[key, t] : transitions_) {
        (void)key;
        if (t.timingKnown && t.duration && at >= t.at && at - t.at < t.duration) return true;
    }
    return false;
}
std::uint64_t FadeModel::end() const {
    std::uint64_t result = 0;
    for (const auto &[key, t] : transitions_) {
        (void)key;
        if (t.timingKnown) result = std::max(result, t.at + t.duration);
    }
    return result;
}
} // namespace kiki::native::led_replay
