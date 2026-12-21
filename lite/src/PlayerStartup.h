#pragma once

#include <atomic>
#include <chrono>
#include <future>

namespace kiki::lite::ui {
// The worker owns the session until it has finished starting or unwinding.
// Closing the window must not dispatch controls to a half-started session,
// abandon the worker or wait on an unready future on the event thread.
template<class Start, class Closing, class Pump>
bool runPlayerStartup(Start start, Closing closing, Pump pump) {
    using namespace std::chrono_literals;
    if (closing()) return false;
    std::atomic_bool cancel{false};
    auto task = std::async(std::launch::async,[&] { return start(cancel); });
    for (;;) {
        if (!cancel && closing()) cancel = true;
        // With no remaining windows FLTK returns immediately. Pace retirement
        // here and still dispatch any outstanding events between waits.
        if (task.wait_for(cancel ? 16ms : 0ms) == std::future_status::ready) break;
        pump(cancel.load());
    }
    const bool ok = task.get();
    return ok && !cancel && !closing();
}
} // namespace kiki::lite::ui
