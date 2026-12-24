#include "DisplayPresenter.h"

#include <atomic>
#include <chrono>
#include <future>
#include <iostream>

using namespace std::chrono_literals;
using kiki::native::DisplayPresenter;

template <class Test>
bool until(Test ready) {
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    while (!ready()) {
        if (std::chrono::steady_clock::now() >= deadline) return false;
        std::this_thread::sleep_for(1ms);
    }
    return true;
}

int main() {
    const auto ui = std::this_thread::get_id();
    std::atomic<int> source{1}, mainFrame{0}, tvFrame{0};
    std::atomic<bool> wrongThread{false};
    std::promise<void> painting, release;
    auto resume = release.get_future();
    DisplayPresenter presenter;
    auto main = [&] {
        if (std::this_thread::get_id() == ui) wrongThread = true;
        const int next = source.load();
        if (next == 2 && mainFrame != 2) {
            painting.set_value();
            resume.wait();
        }
        mainFrame = next;
    };
    auto tv = [&] {
        if (std::this_thread::get_id() == ui) wrongThread = true;
        tvFrame = source.load();
    };
    if (!presenter.bind(false, main, false) || !presenter.bind(true, tv, false)) return 1;
    // No message pump. Both targets must advance while this thread waits.
    if (!until([&] { return mainFrame == 1 && tvFrame == 1; })) return 2;
    source = 2;
    presenter.notify();
    const bool started = painting.get_future().wait_for(2s) == std::future_status::ready;
    auto producer = std::async(std::launch::async, [&] {
        for (int i = 3; i <= 1000; ++i) {
            source = i;
            presenter.notify();
        }
    });
    const bool independent = producer.wait_for(2s) == std::future_status::ready;
    release.set_value();
    producer.get();
    if (!started || !independent) return 3;
    if (!until([&] { return mainFrame == 1000 && tvFrame == 1000; })) return 4;

    presenter.detach(true);
    source = 1001;
    presenter.notify();
    if (!until([&] { return mainFrame == 1001; }) || tvFrame != 1000) return 5;
    presenter.stop();
    if (presenter.active(false) || presenter.active(true)) return 6;
    // External systems update their snapshots without explicit notifications.
    if (!presenter.bind(true, tv, true) || !until([&] { return tvFrame == 1001; })) return 7;
    source = 1002;
    if (!until([&] { return tvFrame == 1002; })) return 8;
    presenter.stop();
    if (wrongThread || mainFrame != 1001) return 9;
    std::cout << "Independent display drawing, coalescing, detach and restart passed\n";
}
