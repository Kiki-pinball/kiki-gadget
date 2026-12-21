#pragma once

#include "modules/runtime/sessions/SwitchHistory.h"
#include <algorithm>
#include <map>

namespace kiki::native::switch_history {

// A capture outlives its source session. Never silently concatenate reconnects,
// rewinds, dropped queues, or a different game's events into one replay.
class Recording {
public:
    bool start(const Batch &batch) {
        if (!batch.available || !batch.precise) return false;
        *this = {};
        recording = true;
        profile = batch.profile;
        generation = batch.generation;
        cursor = batch.cursor;
        dropped = batch.dropped;
        return true;
    }
    void accept(const Batch &batch, std::uint64_t nowMs) {
        if (!recording) return;
        if (!batch.available || batch.generation != generation || batch.profile != profile) {
            problem = L"Recording stopped: the runtime session changed or disconnected.";
            recording = false;
            return;
        }
        if (!batch.precise || batch.gap || batch.dropped != dropped)
            problem = L"Some events may be missing. Start a new capture before saving a playtest.";
        for (const auto &edge : batch.edges) {
            if (edge.cursor <= cursor) continue;
            if (!edge.precise || edge.manualId.empty() ||
                (!edges.empty() && (edge.timestampNs < edges.back().timestampNs ||
                                    edge.sequence <= edges.back().sequence)))
                problem = L"Timing or switch identity is incomplete. This capture cannot be replayed.";
            lastObservedMs = nowMs;
            edges.push_back(edge);
        }
        cursor = batch.cursor;
        updateEnd(nowMs);
    }
    void stop(std::uint64_t nowMs) {
        if (recording) updateEnd(nowMs);
        recording = false;
    }
    bool canSave() const { return !recording && !edges.empty() && problem.empty(); }

    bool recording = false;
    std::wstring profile;
    std::wstring problem;
    std::vector<Edge> edges;
    std::uint64_t cursor = 0;
    std::uint64_t endUs = 0;
private:
    void updateEnd(std::uint64_t nowMs) {
        if (!edges.empty() && edges.back().timestampNs >= edges.front().timestampNs)
            endUs = (edges.back().timestampNs - edges.front().timestampNs) / 1000 +
                (nowMs >= lastObservedMs ? nowMs - lastObservedMs : 0) * 1000;
    }
    std::uint64_t generation = 0;
    std::uint64_t dropped = 0;
    std::uint64_t lastObservedMs = 0;
};

std::string playtestJson(const Recording &recording, const std::wstring &name);

} // namespace kiki::native::switch_history
