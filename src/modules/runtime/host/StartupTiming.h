#pragma once
#include "RuntimeHostTypes.h"
#include <kiki/kiki_runtime.h>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>

namespace kiki::native {

// One local Run ROM session. Only the metadata worker touches files until
// the host joins it. Input and electrical callbacks only enqueue observations.
class StartupTiming {
    using Clock = std::chrono::steady_clock;
    struct Event {
        long long us;
        bool coil;
        std::string id;
        int value;
        int detail;
    };
    std::ofstream csv_, rgb_;
    Clock::time_point epoch_;
    std::mutex lock_;
    std::vector<Event> pending_;
    size_t dropped_ = 0;
    uint64_t previous_ = 0;
    unsigned frames_ = 0;
    bool finished_ = false;

    void drain() {
        std::vector<Event> events;
        size_t lost = 0;
        {
            std::lock_guard guard(lock_);
            events.swap(pending_);
            lost = dropped_;
            dropped_ = 0;
        }
        for (const auto &e : events)
            csv_ << e.us << (e.coil ? ",coil," : ",switch,") << e.id << ','
                 << e.value << ',' << e.detail << '\n';
        if (lost) csv_ << elapsed() << ",lost," << lost << '\n';
    }

    void thumbnail(const DisplaySnapshot &f, long long us) {
        if (!f.width || !f.height || f.sequence == previous_ ||
            f.bgra.size() / 4 / f.width < f.height || !rgb_) return;
        std::array<char, 80 * 45 * 3> pixels{};
        size_t pos = 0;
        for (size_t y = 0; y < 45; ++y) {
            for (size_t x = 0; x < 80; ++x) {
                const auto offset = (((2*y+1)*f.height/90)*f.width + (2*x+1)*f.width/160)*4;
                for (int i : {2,1,0}) pixels[pos++] = static_cast<char>(f.bgra[offset+i]);
            }
        }
        rgb_.write(pixels.data(), pixels.size());
        if (!rgb_) { csv_ << us << ",frame_error\n"; return; }
        csv_ << us << ",frame," << f.sequence << ',' << frames_++ << '\n';
        previous_ = f.sequence;
    }

public:
    explicit StartupTiming(const std::filesystem::path &directory)
        : csv_(directory / "startup-timing.csv", std::ios::binary),
          rgb_(directory / "startup-frames.rgb", std::ios::binary), epoch_(Clock::now()) {
        csv_ << "0,create\n";
    }
    long long elapsed() const {
        return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-epoch_).count();
    }
    void event(bool coil, const std::string &id, int value, int detail) {
        const auto us = elapsed();
        if (us >= 120000000) return;
        std::lock_guard guard(lock_);
        if (pending_.size() < 512) pending_.push_back({us, coil, id, value, detail});
        else ++dropped_;
    }
    void finish() {
        if (finished_) return;
        drain();
        csv_ << elapsed() << ",end\n";
        csv_.close();
        rgb_.close();
        finished_ = true;
    }
    bool active() {
        if (elapsed() >= 120000000) finish();
        return !finished_ && csv_.good();
    }
    void status(int result, const kiki_runtime_startup_status_t &s) {
        csv_ << elapsed() << ",status," << result << ',' << s.status << ',' << s.reason_flags
             << ',' << s.entered_roots << ',' << s.completed_roots << ',' << s.required_roots
             << ',' << s.reinitialization_generation << '\n';
    }
    void sample(int result, const kiki_runtime_start_diagnostics_t &d, const DisplaySnapshot *f) {
        const auto us = elapsed();
        csv_ << us << ",devices," << result << ',' << d.status << ',' << d.valid_fields
             << ',' << d.phase_mask << ',' << d.summed_balls << ',' << d.installed_balls << '\n';
        if (f) thumbnail(*f, us);
        drain();
        rgb_.flush();
        csv_.flush();
    }
};
}
