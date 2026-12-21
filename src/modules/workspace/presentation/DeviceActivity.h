#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>

namespace kiki::native::device_activity {

struct Event {
    std::uint64_t sequence = 0;
    std::wstring key;
    bool active = false;
    std::uint64_t observedMs = 0;
    std::uint32_t durationMs = 0;
    double power = 0;
    bool powerKnown = false;
    std::wstring operation;
    bool durationKnown = false;
    std::optional<std::uint64_t> sourceTimeUs;
};
struct Row {
    bool active = false;
    std::uint64_t count = 0;
    std::uint64_t lastMs = 0;
    std::uint32_t durationMs = 0;
    double power = 0;
    bool powerKnown = false;
    bool fired = false;
    bool durationKnown = false;
    std::optional<std::uint64_t> startedUs;
};

// Counts observed OFF -> ON edges. A refresh or an ON -> ON continuation is
// not another activation; the count is not proof of physical mechanism motion.
class Tracker {
public:
    static bool supported(const std::wstring &key) {
        return key.rfind(L"driver:", 0) == 0 || key.rfind(L"servo:", 0) == 0;
    }
    void reset(std::uint64_t cursor) { rows_.clear(); cursor_ = cursor; incomplete_ = false; }
    void baseline(const std::wstring &key, bool active) {
        if (supported(key)) rows_[key].active = active;
    }
    void observe(const Event &event) {
        if (event.sequence <= cursor_) return;
        cursor_ = event.sequence;
        if (!supported(event.key) || event.operation == L"config") return;
        auto &row = rows_[event.key];
        if (event.active && !row.active) {
            ++row.count;
            row.lastMs = event.observedMs;
            row.fired = true;
            row.startedUs = event.sourceTimeUs;
        }
        if (!event.active && row.active && row.startedUs && event.sourceTimeUs) {
            if (*event.sourceTimeUs >= *row.startedUs && (*event.sourceTimeUs - *row.startedUs) / 1000 <= UINT32_MAX) {
                row.durationMs = std::uint32_t((*event.sourceTimeUs - *row.startedUs) / 1000);
                row.durationKnown = true;
            } else row.durationKnown = false;
            row.startedUs.reset();
        }
        if (event.active) {
            row.durationMs = event.durationMs;
            row.durationKnown = event.durationKnown;
            row.power = event.power;
            row.powerKnown = event.powerKnown;
        }
        row.active = event.active;
    }
    void loseHistory(std::uint64_t cursor) {
        cursor_ = cursor;
        incomplete_ = true;
        for (auto& [key, row] : rows_) { (void)key; row.startedUs.reset(); }
    }
    const Row *find(const std::wstring &key) const {
        auto found = rows_.find(key);
        return found == rows_.end() ? nullptr : &found->second;
    }
    bool recent(const std::wstring &key, std::uint64_t now) const {
        const auto *row = find(key);
        return row && row->fired && now >= row->lastMs && now - row->lastMs < 600;
    }
    std::uint64_t cursor() const { return cursor_; }
    bool incomplete() const { return incomplete_; }
private:
    std::map<std::wstring, Row> rows_;
    std::uint64_t cursor_ = 0;
    bool incomplete_ = false;
};

}  // namespace kiki::native::device_activity
