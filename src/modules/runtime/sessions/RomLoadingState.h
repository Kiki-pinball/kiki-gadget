#pragma once

#include <cstdint>

namespace kiki::native::rom_loading {

enum class Update { None, Slow, DisplayAvailable, Stopped };

inline const wchar_t *displayPlaceholder(bool preparing, bool running, bool secondary = false) {
    if (running) return secondary ? L"Waiting for the second screenâ€¦" : L"Waiting for the first ROM frameâ€¦";
    if (preparing) return L"Loading\u2026";
    return L"Start ROM testing from the Kiki Launchpad";
}

class State {
public:
    void begin(std::uint64_t now) { active_ = true; slow_ = false; started_ = now; }
    void reset() { active_ = false; slow_ = false; }
    bool active() const { return active_; }

    // A running runtime is not proof that it has published a display.
    // The first frame ends this indicator, not the ROM's own boot sequence.
    Update observe(bool running, bool hasDisplay, std::uint64_t now) {
        if (!active_) return Update::None;
        if (!running) { reset(); return Update::Stopped; }
        if (hasDisplay) { reset(); return Update::DisplayAvailable; }
        if (!slow_ && now >= started_ && now - started_ >= 60000) {
            slow_ = true;
            return Update::Slow;
        }
        return Update::None;
    }

private:
    bool active_ = false;
    bool slow_ = false;
    std::uint64_t started_ = 0;
};

} // namespace kiki::native::rom_loading
