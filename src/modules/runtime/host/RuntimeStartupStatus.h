#pragma once
#include <kiki/kiki_runtime.h>
#include <kiki_host_catalog.h>

namespace kiki::native::startup {

enum class Banner { Hidden, Initializing, Unknown };

// Match the plugin's single startup indicator. This observes startup only;
// neither COMPLETE nor any other status controls input or implies game mode.
constexpr Banner forSnapshot(Banner previous, int32_t result,
                             const kiki_runtime_startup_status_t &snapshot) {
    if (result != KIKI_HOST_OK)
        return previous == Banner::Hidden ? previous : Banner::Unknown;
    if (snapshot.struct_size != sizeof(snapshot) ||
        snapshot.status_version != KIKI_STARTUP_STATUS_VERSION || snapshot.reserved)
        return Banner::Unknown;
    if (snapshot.status == KIKI_STARTUP_UNAVAILABLE) return Banner::Hidden;
    if (!snapshot.runtime_instance_id || !snapshot.session_generation) return Banner::Unknown;
    switch (snapshot.status) {
    case KIKI_STARTUP_INITIALIZING:
        return !snapshot.reason_flags && snapshot.reinitialization_generation && snapshot.required_roots &&
            snapshot.completed_roots <= snapshot.entered_roots && snapshot.entered_roots <= snapshot.required_roots
            ? Banner::Initializing : Banner::Unknown;
    case KIKI_STARTUP_UNKNOWN: return Banner::Unknown;
    case KIKI_STARTUP_COMPLETE:
        return !snapshot.reason_flags && snapshot.reinitialization_generation && snapshot.required_roots &&
            snapshot.entered_roots == snapshot.required_roots &&
            snapshot.completed_roots == snapshot.required_roots ? Banner::Hidden : Banner::Unknown;
    default: return Banner::Unknown;
    }
}

constexpr Banner current(Banner last, uint64_t sampledAt, uint64_t nowMs) {
    return last == Banner::Initializing && nowMs > sampledAt && nowMs - sampledAt > 1000
        ? Banner::Unknown : last;
}

// A status sample can expire without proving completion. Bound a stuck
// generation even if the observer keeps returning the same valid snapshot.
struct StartupWindow {
    uint64_t instance = 0, session = 0, generation = 0, sinceMs = 0;
    uint64_t sampledAt = 0;
    Banner last = Banner::Hidden;

    // Use the same host query as VPX. The tools adapter collapses BUSY into
    // INVALID_STATE. A competing reader supplies no new sample and must not
    // either clear the banner or extend its lifetime.
    constexpr Banner update(int32_t result, const kiki_runtime_startup_status_t &s, uint64_t nowMs) {
        if (result == KIKI_HOST_BUSY) return current(last, sampledAt, nowMs);
        sampledAt = nowMs;
        last = filter(forSnapshot(last, result, s), s, nowMs);
        return last;
    }

private:
    constexpr Banner filter(Banner next, const kiki_runtime_startup_status_t &s, uint64_t nowMs) {
        if (next != Banner::Initializing) return next;
        if (instance != s.runtime_instance_id || session != s.session_generation ||
            generation != s.reinitialization_generation) {
            instance = s.runtime_instance_id;
            session = s.session_generation;
            generation = s.reinitialization_generation;
            sinceMs = nowMs;
        }
        return nowMs - sinceMs < 90000 ? next : Banner::Unknown;
    }
};

inline const wchar_t *text(Banner banner) {
    return banner == Banner::Initializing ? L"INITIALIZING - PLEASE WAIT" : L"";
}

}  // namespace kiki::native::startup
