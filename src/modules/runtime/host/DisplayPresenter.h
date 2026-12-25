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

    // Each window has its own lifetime lock. Retire its target before waiting
    // so a stream of new frames cannot repeatedly pass a pending detach.
    bool bind(bool secondary, Draw draw, bool poll) {
        if (!thread_.joinable()) {
            try {
                thread_ = std::thread([this, poll] { run(poll); });
            } catch (const std::system_error &) {
                return false;
            }
        }
        {
            auto &target = targets_[secondary];
            std::lock_guard lock(target.mutex);
            target.draw = std::move(draw);
            target.active = true;
        }
        notify();
        return true;
    }

    bool active(bool secondary) const { return targets_[secondary].active.load(); }

    void detach(bool secondary) {
        auto &target = targets_[secondary];
        if (!target.active.exchange(false)) return;
        std::lock_guard lock(target.mutex);
        target.draw = {};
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
            for (auto &target : targets_) {
                if (!target.active) continue;
                std::lock_guard lock(target.mutex);
                if (!target.active) continue;
                try { target.draw(); }
                catch (const std::exception &) {
                    // Leave the last picture intact and retry on the next pass.
                }
            }
        }
    }

    struct Target {
        std::mutex mutex;
        Draw draw;
        std::atomic<bool> active{false};
    };
    std::mutex signalMutex_;
    std::condition_variable signal_;
    bool pending_ = false, stopping_ = false;
    std::array<Target, 2> targets_;
    std::thread thread_;
};

} // namespace kiki::native
