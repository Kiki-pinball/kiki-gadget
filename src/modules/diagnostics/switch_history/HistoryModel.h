#pragma once

#include "SwitchRecording.h"
#include <cwctype>
#include <set>

namespace kiki::native::switch_history {

struct Filter {
    bool whitelist = false;
    std::set<std::wstring> ids;
    static std::wstring normalized(std::wstring id) {
        for (auto &character : id) character = std::towupper(character);
        return id;
    }
    void parse(const std::wstring &text) {
        ids.clear();
        std::wstring token;
        for (wchar_t character : text + L",") {
            if (std::iswspace(character) || character == L',' || character == L';') {
                if (!token.empty()) ids.insert(normalized(token));
                token.clear();
            } else token += character;
        }
    }
    bool includes(const Edge &edge) const {
        return (ids.count(normalized(edge.manualId)) != 0) == whitelist;
    }
    Recording select(const Recording &source) const {
        auto result = source;
        result.edges.clear();
        for (const auto &edge : source.edges) if (includes(edge)) result.edges.push_back(edge);
        if (!result.edges.empty()) {
            const auto offset = (result.edges.front().timestampNs - source.edges.front().timestampNs) / 1000;
            result.endUs = source.endUs > offset ? source.endUs - offset : 0;
        }
        return result;
    }
};

struct Capture {
    Recording recording;
    std::wstring directory;
    std::uint64_t generation = 0;
    int source = 0;
};

// Observation never takes input ownership. Session boundaries retain the old
// capture instead of silently joining two games or rewinds into one playtest.
class History {
public:
    std::vector<Capture> captures;
    std::uint64_t cursor() const { return captures.empty() ? 0 : captures.back().recording.cursor; }
    bool sameSession(const Batch &batch, int source) const {
        return !captures.empty() && captures.back().generation == batch.generation &&
            captures.back().source == source && captures.back().recording.profile == batch.profile;
    }
    void observe(Batch batch, int source, const std::wstring &directory, std::uint64_t nowMs) {
        if (!batch.available) {
            // The old source may have ended while the window was hidden. Its
            // unknown disconnected interval must not become replay hold time.
            if (!captures.empty()) captures.back().recording.recording = false;
            connected_ = false;
            return;
        }
        if (!connected_ || !sameSession(batch, source)) {
            if (!batch.precise) return; // Retry automatically when attachment/health is ready.
            if (!captures.empty()) captures.back().recording.recording = false;
            Capture capture;
            capture.directory = directory;
            capture.generation = batch.generation;
            capture.source = source;
            auto baseline = batch;
            baseline.cursor = batch.edges.empty() ? batch.cursor : batch.edges.front().cursor - 1;
            capture.recording.start(baseline);
            // Before opening we retain only the transport tail, not the whole game.
            // A truncated beginning is OK; loss *within* a capture is not.
            batch.gap = batch.dropped != 0 && !batch.edges.empty();
            captures.push_back(std::move(capture));
            connected_ = true;
        }
        captures.back().recording.accept(batch, nowMs);
    }
    bool connected() const { return connected_; }
private:
    bool connected_ = false;
};

} // namespace kiki::native::switch_history
