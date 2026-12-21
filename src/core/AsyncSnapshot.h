#pragma once

#include <atomic>
#include <exception>
#include <functional>
#include <memory>
#include <thread>
#include <utility>

namespace kiki {

// UI-owned request/result handoff. At most one worker and one replacement
// request exist. A superseded result is never applied to the current view.
// Work captures values, never the view or its HWND. Polling never waits for IO.
template<class T> class AsyncSnapshot {
public:
    using Work = std::function<T(const std::atomic<bool> &)>;
    ~AsyncSnapshot() { stop(); }
    void request(Work work) {
        const bool active = worker_.joinable() || ready_.load();
        pending_ = std::move(work);
        ++requested_;
        if (active) cancel_.store(true);
        else launch();
    }
    bool busy() const { return worker_.joinable() || ready_.load() || bool(pending_); }
    std::unique_ptr<T> take() {
        if (!ready_.load()) return {};
        if (worker_.joinable()) worker_.join();
        ready_.store(false);
        const bool current = running_ == requested_;
        auto result = current ? std::move(result_) : nullptr;
        auto error = current ? error_ : std::exception_ptr{};
        result_.reset();
        error_ = {};
        if (pending_) launch();
        if (error) std::rethrow_exception(error);
        return result;
    }
    // Signal all cooperating owners before joining any one of them. This
    // avoids waiting on a worker that is itself queued behind another owner.
    // Ask an in-flight operation to stop while retaining its final result.
    // A late request can race a successful commit that the caller must see.
    void requestCancel() { cancel_.store(true); }
    void cancel() {
        pending_ = {};
        ++requested_;
        cancel_.store(true);
    }
    void stop() {
        cancel();
        if (worker_.joinable()) worker_.join();
        ready_.store(false);
        result_.reset();
        error_ = {};
    }
private:
    void launch() {
        auto work = std::move(pending_);
        pending_ = {};
        running_ = requested_;
        cancel_.store(false);
        try { worker_ = std::thread([this, work = std::move(work)] {
            try { result_ = std::make_unique<T>(work(cancel_)); }
            catch (...) { error_ = std::current_exception(); }
            ready_.store(true);
        }); } catch (...) { error_ = std::current_exception(); ready_.store(true); }
    }
    Work pending_;
    std::thread worker_;
    std::atomic<bool> cancel_{false}, ready_{false};
    unsigned long long requested_ = 0, running_ = 0;
    std::unique_ptr<T> result_;
    std::exception_ptr error_;
};

} // namespace kiki
