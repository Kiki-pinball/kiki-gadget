#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <atomic>
#include <functional>
#include <memory>
#include <thread>
#include <vector>

/* The threading pattern every tool window shares: jobs run on their own
 * thread, poll a cancel token through their progress callbacks, and hand a
 * heap result back through PostMessage so the thread never touches window
 * state. Header-only, like the themed list box, so a window adopts it
 * without a new source bundle. */
namespace kiki::native::tool_workers {

using CancelToken = std::shared_ptr<std::atomic<bool>>;

/* Threads a window started. Destroying the pool cancels every token and
 * joins, so no job outlives the window that owns it. */
class WorkerPool {
public:
    WorkerPool() = default;
    ~WorkerPool() {
        cancelAll();
        for (Entry &entry : entries_)
            if (entry.thread.joinable()) entry.thread.join();
    }
    WorkerPool(const WorkerPool &) = delete;
    WorkerPool &operator=(const WorkerPool &) = delete;

    CancelToken run(std::function<void(const CancelToken &)> job) {
        reap();
        Entry entry;
        entry.cancel = std::make_shared<std::atomic<bool>>(false);
        entry.finished = std::make_shared<std::atomic<bool>>(false);
        CancelToken cancel = entry.cancel;
        auto finished = entry.finished;
        entry.thread = std::thread([job = std::move(job), cancel, finished]() {
            job(cancel);
            finished->store(true);
        });
        entries_.push_back(std::move(entry));
        return cancel;
    }

    void cancelAll() {
        for (Entry &entry : entries_) entry.cancel->store(true);
    }

    /* Joins threads that already finished so the pool stays small. */
    void reap() {
        for (auto entry = entries_.begin(); entry != entries_.end();) {
            if (entry->finished->load()) {
                if (entry->thread.joinable()) entry->thread.join();
                entry = entries_.erase(entry);
            } else {
                ++entry;
            }
        }
    }

private:
    struct Entry {
        std::thread thread;
        CancelToken cancel;
        std::shared_ptr<std::atomic<bool>> finished;
    };
    std::vector<Entry> entries_;
};

/* Posts a heap result to the window; the receiver owns it. A destroyed
 * window fails the post and the result is freed here instead. */
template <typename T>
void postResult(HWND window, UINT message, WPARAM wParam,
                std::unique_ptr<T> result) {
    if (window && PostMessageW(window, message, wParam,
                               reinterpret_cast<LPARAM>(result.get())))
        result.release();
}

}  // namespace kiki::native::tool_workers
