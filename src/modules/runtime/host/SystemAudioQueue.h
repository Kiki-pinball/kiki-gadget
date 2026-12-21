#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

namespace kiki::native {

// Exactly one module worker produces samples. The audio sink consumes them
// without taking a lock or entering a module. Each cursor owns its own end
// of the ring. Unpublished and unread samples are never accessed concurrently.
class SystemAudioQueue {
public:
    void reset(uint32_t rate, uint32_t channels, bool floating) {
        channels_ = channels;
        capacity_ = std::max<uint32_t>(1024, rate / 4); // 250 ms at normal rates.
        const size_t samples = size_t(capacity_) * channels;
        pcm_.resize(floating ? 0 : samples);
        floats_.resize(floating ? samples : 0);
        write_ = 0;
        read_ = 0;
    }

    // The worker can write up to this many contiguous frames at the tail.
    uint32_t writable() const {
        const auto w = write_.load(std::memory_order_relaxed);
        const auto free = capacity_ - (w - read_.load(std::memory_order_acquire));
        return static_cast<uint32_t>(std::min<uint64_t>(free, capacity_ - w % capacity_));
    }
    int16_t *pcm() { return pcm_.data() + tail(); }
    float *floats() { return floats_.data() + tail(); }
    void publish(uint32_t frames) {
        write_.store(write_.load(std::memory_order_relaxed) + frames, std::memory_order_release);
    }

    // Quantize only at the Windows sink. Float data stays intact until then.
    size_t read(int16_t *out, size_t frames) {
        const auto r = read_.load(std::memory_order_relaxed);
        const auto available = write_.load(std::memory_order_acquire) - r;
        const size_t count = std::min<size_t>(frames, static_cast<size_t>(available));
        if (!count) return 0;
        const size_t offset = static_cast<size_t>(r % capacity_);
        const size_t first = std::min<size_t>(count, capacity_ - offset);
        copy(out, offset * channels_, first * channels_);
        if (count != first) copy(out + first * channels_, 0, (count - first) * channels_);
        read_.store(r + count, std::memory_order_release);
        return count;
    }

private:
    size_t tail() const { return size_t(write_.load(std::memory_order_relaxed) % capacity_) * channels_; }
    void copy(int16_t *out, size_t offset, size_t samples) const {
        if (!pcm_.empty()) {
            std::copy_n(pcm_.data() + offset, samples, out);
            return;
        }
        for (size_t i = 0; i < samples; ++i) {
            const double value = std::clamp(double(floats_[offset + i]), -1.0, 1.0);
            out[i] = static_cast<int16_t>(std::lround(value * (value < 0 ? 32768.0 : 32767.0)));
        }
    }
    uint32_t capacity_ = 0, channels_ = 0;
    std::vector<int16_t> pcm_;
    std::vector<float> floats_;
    std::atomic<uint64_t> write_{0}, read_{0};
};

} // namespace kiki::native
