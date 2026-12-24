#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <functional>
#include <mutex>
#include <system_error>
#include <thread>
#include <utility>

namespace kiki::native {

// One worker for both screens. The producer only signals availability. If
// several frames arrive during a draw, the next pass takes the latest pair.
class DisplayPresenter {
public:
    using Draw = std::function<void()>;

    ~DisplayPresenter() { stop(); }

    // The UI owns binding and unbinding. Waiting for an in-flight draw here
    // makes detach a lifetime boundary for the window and its drawing state.
    bool bind(bool secondary, Draw draw, bool poll) {
        if (!thread_.joinable()) {
            try {
                thread_ = std::thread([this, poll] { run(poll); });
            } catch (const std::system_error &) {
                return false;
            }
        }
        {
            std::lock_guard lock(targetsMutex_);
            targets_[secondary] = std::move(draw);
            active_[secondary] = true;
        }
        notify();
        return true;
    }

    bool active(bool secondary) const { return active_[secondary].load(); }

    void detach(bool secondary) {
        if (!active(secondary)) return;
        std::lock_guard lock(targetsMutex_);
        active_[secondary] = false;
        targets_[secondary] = {};
    }

    void notify() {
        if (!active(false) && !active(true)) return;
        {
            std::lock_guard lock(signalMutex_);
            pending_ = true;
        }
        signal_.notify_one();
    }

    void stop() {
        if (!thread_.joinable()) return;
        {
            std::lock_guard lock(signalMutex_);
            stopping_ = true;
        }
        signal_.notify_one();
        thread_.join();
        stopping_ = pending_ = false;
        detach(false);
        detach(true);
    }

private:
    void run(bool poll) {
        using namespace std::chrono_literals;
        for (;;) {
            {
                std::unique_lock lock(signalMutex_);
                const auto ready = [this] { return pending_ || stopping_; };
                // Independent systems publish their own snapshots. SPIKE
                // wakes on publication, with a slower retry for idle banners.
                if (active(false) || active(true))
                    signal_.wait_for(lock, poll ? 4ms : 50ms, ready);
                else
                    signal_.wait(lock, ready);
                if (stopping_) return;
                pending_ = false;
            }
            std::lock_guard lock(targetsMutex_);
            for (auto &draw : targets_) {
                if (!draw) continue;
                try { draw(); }
                catch (const std::exception &) {
                    // Leave the last picture intact and retry on the next pass.
                }
            }
        }
    }

    std::mutex signalMutex_, targetsMutex_;
    std::condition_variable signal_;
    bool pending_ = false, stopping_ = false;
    std::array<Draw, 2> targets_;
    std::array<std::atomic_bool, 2> active_{{false, false}};
    std::thread thread_;
};

} // namespace kiki::native
