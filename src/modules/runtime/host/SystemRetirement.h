#pragma once
#include "SystemSession.h"
#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

// Stopping a system session can take tens of seconds: the module joins its
// machine and the host ABI may report BUSY until callers drain. Sessions are
// therefore stopped and destroyed on threads of their own, never on the UI
// thread. The UI shows a stopping state while any is pending and waits for
// them before the process exits.
namespace kiki::native::system_retirement {

struct Registry {
    std::mutex guard;
    std::condition_variable done;
    size_t pending = 0;
    // Shutdown reports other than a clean close, until the UI takes them.
    std::vector<std::wstring> failures;
};
// Never destroyed: a retirement thread may still finish while the process
// exits, and it must never touch a destroyed mutex or condition variable.
inline Registry &registry() {
    static Registry *value = new Registry;
    return *value;
}

// Sessions still stopping and shutdown failures not yet taken, read together
// under one lock, so a decision never sees one without the other.
struct Snapshot {
    size_t pending = 0;
    size_t failures = 0;
};
inline Snapshot snapshot() {
    auto &r = registry();
    std::lock_guard<std::mutex> lock(r.guard);
    return {r.pending, r.failures.size()};
}

inline size_t pending() {
    auto &r = registry();
    std::lock_guard<std::mutex> lock(r.guard);
    return r.pending;
}

// Starts a detached thread; throws when none can be created. Tests replace it
// to exercise that failure.
using ThreadStarter = std::function<void(std::function<void()>)>;
inline ThreadStarter &threadStarter() {
    static ThreadStarter *value = new ThreadStarter([](std::function<void()> run) { std::thread(std::move(run)).detach(); });
    return *value;
}

// Runs blocking shutdown work on its own thread, counted as pending until it
// returns. The work returns a failure report, or an empty one when clean.
// When no thread can be created, work that must run (a session's stop, which
// lets the machine flush its saves) runs here, blocking the caller; other work
// is never waited on: it and everything it holds stay alive until the process
// exits, so nothing is released or deleted that may still be in use.
inline void retireWork(std::function<std::wstring()> work, bool mustRun = false) {
    auto &r = registry();
    {
        std::lock_guard<std::mutex> lock(r.guard);
        ++r.pending;
    }
    auto owned = std::make_shared<std::function<std::wstring()>>(std::move(work));
    auto run = [owned] {
        std::wstring report;
        try { report = (*owned)(); } catch (...) { report = L"Shutdown failed"; }
        auto &r = registry();
        std::lock_guard<std::mutex> lock(r.guard);
        if (!report.empty()) r.failures.push_back(report);
        --r.pending;
        r.done.notify_all();
    };
    try {
        threadStarter()(run);
    } catch (...) {
        if (mustRun) {
            run();
            return;
        }
        new std::shared_ptr<std::function<std::wstring()>>(owned);
        std::lock_guard<std::mutex> lock(r.guard);
        r.failures.push_back(L"Shutdown could not start; its resources stay until Gadget exits");
        --r.pending;
        r.done.notify_all();
    }
}
inline void retireWork(std::function<void()> work) {
    retireWork(std::function<std::wstring()>([work = std::move(work)] { work(); return std::wstring(); }));
}

// Returns at once; the session stops and is destroyed on its own thread, or
// here when no thread can be created.
inline void retire(std::unique_ptr<SystemSession> session) {
    if (!session) return;
    auto owned = std::make_shared<std::unique_ptr<SystemSession>>(std::move(session));
    retireWork(std::function<std::wstring()>([owned] {
        (*owned)->stop();
        auto report = (*owned)->shutdownReport();
        owned->reset();
        return report.empty() || report == L"Closed" ? std::wstring() : report;
    }), true);
}

// Shutdown reports that were not a clean close, oldest first; each is returned once.
inline std::vector<std::wstring> takeFailures() {
    auto &r = registry();
    std::lock_guard<std::mutex> lock(r.guard);
    return std::exchange(r.failures, {});
}

// Waits until no session is stopping, or the timeout passes. True when none is left.
inline bool wait(std::chrono::milliseconds timeout) {
    auto &r = registry();
    std::unique_lock<std::mutex> lock(r.guard);
    return r.done.wait_for(lock, timeout, [&] { return r.pending == 0; });
}

}  // namespace kiki::native::system_retirement
