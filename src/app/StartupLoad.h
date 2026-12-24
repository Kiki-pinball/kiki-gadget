#pragma once

#include <atomic>
#include <exception>
#include <memory>
#include <thread>
#include <utility>

namespace kiki::gadget_app {

// A one-shot startup load. The UI polls readiness without waiting; only take()
// transfers the result. Shutdown cancels and joins before captured data dies.
template<class Result> class StartupLoad {
public:
    ~StartupLoad() { stop(); }
    template<class Work> void start(Work work) {
        worker_ = std::thread([this, work = std::move(work)]() mutable {
            try { result_ = work(cancelled_); }
            catch (...) { error_ = std::current_exception(); }
            ready_.store(true);
        });
    }
    bool ready() const { return ready_.load(); }
    void cancel() { cancelled_.store(true); }
    void stop() {
        cancel();
        if (worker_.joinable()) worker_.join();
    }
    std::unique_ptr<Result> take() {
        if (!ready()) return {};
        if (worker_.joinable()) worker_.join();
        if (error_) std::rethrow_exception(error_);
        return std::move(result_);
    }
private:
    std::thread worker_;
    std::atomic<bool> ready_{false}, cancelled_{false};
    std::unique_ptr<Result> result_;
    std::exception_ptr error_;
};

}  // namespace kiki::gadget_app
