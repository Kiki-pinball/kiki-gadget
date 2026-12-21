#include "LedReplay.h"
#include <algorithm>

namespace kiki::native::led_replay {
namespace {
void applyFades(const PacketComparison &p, bool timed, FadeModel &captured, FadeModel &current) {
    if (p.malformed || p.truncated || p.stage.find(L"dropped") != p.stage.npos ||
        p.stage == L"capture-error" || p.decodeError == L"Unsupported recording format") {
        captured.invalidate(); current.invalidate();
    }
    if (p.stage != L"output") return;
    if (!p.capturedComplete) captured.invalidate();
    captured.apply(p.captured, p.offsetMs, timed);
    if (p.currentAvailable) current.apply(p.current, p.offsetMs, timed);
    else current.invalidate();
}
}
void Playback::clear() {
    cursor_ = 0; offsetMs_ = 0;
    levels_.clear(); currentLevels_.clear();
    capturedFades_ = {}; currentFades_ = {};
}
void Playback::reset(const Comparison *comparison, bool current) {
    comparison_ = comparison; current_ = current;
    clear();
    durationMs_ = 0;
    if (!comparison_) return;
    // Only surviving ramps extend the timeline; interrupted ramps do not.
    FadeModel captured, decoded;
    for (const auto &p : comparison_->packets) {
        applyFades(p, comparison_->timed, captured, decoded);
        durationMs_ = std::max(durationMs_, p.offsetMs);
    }
    durationMs_ = std::max({durationMs_, captured.end(), decoded.end()});
    durationMs_ = std::max(durationMs_, comparison_->runtimeDurationMs);
}
std::uint64_t Playback::duration() const { return durationMs_; }
bool Playback::finished() const {
    return !comparison_ || (cursor_ >= comparison_->packets.size() && offsetMs_ >= durationMs_);
}
void Playback::step() {
    if (!comparison_) return;
    if (cursor_ >= comparison_->packets.size()) { offsetMs_ = durationMs_; return; }
    const auto &packet = comparison_->packets[cursor_++];
    offsetMs_ = packet.offsetMs;
    applyFades(packet, comparison_->timed, capturedFades_, currentFades_);
    if (packet.stage != L"output") return;
    const auto apply = [](const auto &events, auto &levels) {
        for (const auto &event : events)
            if (event.kind == 1)
                levels[{event.slot, event.index}] = std::clamp(event.level, 0, 255);
    };
    apply(packet.captured, levels_);
    if (packet.currentAvailable) apply(packet.current, currentLevels_);
}
void Playback::seekPacket(std::size_t appliedCount) {
    if (!comparison_) return;
    appliedCount = std::min(appliedCount, comparison_->packets.size());
    if (appliedCount < cursor_) clear();
    while (cursor_ < appliedCount) step();
    offsetMs_ = cursor_ ? comparison_->packets[cursor_ - 1].offsetMs : 0;
}
void Playback::back() { seekPacket(cursor_ ? cursor_ - 1 : 0); }
void Playback::seekPoint(std::uint64_t offsetMs, std::size_t appliedCount) {
    seekPacket(appliedCount);
    offsetMs_ = std::clamp(offsetMs, offsetMs_, durationMs_);
}
void Playback::advance(std::uint64_t offsetMs) {
    if (!comparison_) return;
    if (offsetMs < offsetMs_) { seek(offsetMs); return; }
    while (cursor_ < comparison_->packets.size() && comparison_->packets[cursor_].offsetMs <= offsetMs)
        step();
    offsetMs_ = std::min(offsetMs, duration());
}
void Playback::seek(std::uint64_t offsetMs) { clear(); advance(offsetMs); }
const FadeModel::Transition *Playback::transition(bool current, int slot, int index) const {
    return (current ? currentFades_ : capturedFades_).find(slot, index);
}
int Playback::displayLevel(bool current, int slot, int index, bool modeled) const {
    if (modeled) if (const auto *t = transition(current, slot, index)) return t->level(offsetMs_);
    const auto &values = levels(current);
    const auto found = values.find({slot, index});
    return found == values.end() ? 0 : found->second;
}
bool Playback::activeFades() const { return capturedFades_.active(offsetMs_) || currentFades_.active(offsetMs_); }
} // namespace kiki::native::led_replay
