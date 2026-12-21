#pragma once

// Whether a table launch may start while an in-app game session runs or shuts
// down. A launch is never queued: the user starts it again when the game has
// stopped.
#include <cstddef>

namespace kiki::native::launch_gate {

enum class Decision {
    Proceed,        // nothing is in the way
    StopAndRefuse,  // start stopping the running game; refuse this request
    Refuse,         // a game is stopping, the window closes, or a teardown failed
};

struct State {
    bool systemRunning = false;   // the app owns an in-app game session, running or faulted
    bool stopping = false;        // a stopped session is still shutting down
    bool closing = false;         // the window is closing
    bool teardownFailed = false;  // the last shutdown was not clean and not yet acknowledged
};

// The inputs at the moment of a request: the shutdown registry's own counts,
// read together, and the UI state. A failure the poll has not yet copied
// counts as much as one it has.
inline State observe(bool systemOwned, size_t stopping, size_t unreportedFailures, bool closing,
                     bool reportedFailure) {
    return {systemOwned, stopping != 0, closing, reportedFailure || unreportedFailures != 0};
}

inline Decision decide(const State &state) {
    if (state.closing) return Decision::Refuse;
    if (state.systemRunning) return Decision::StopAndRefuse;
    if (state.stopping || state.teardownFailed) return Decision::Refuse;
    return Decision::Proceed;
}

}  // namespace kiki::native::launch_gate
