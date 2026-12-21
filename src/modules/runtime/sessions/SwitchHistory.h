#pragma once

#include <algorithm>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace kiki::native::switch_history {

struct Edge {
    std::uint64_t cursor = 0; // Local switch-only order; devbus also counts outputs.
    std::uint64_t sequence = 0;
    std::uint64_t timestampNs = 0;
    std::wstring manualId;
    std::wstring name;
    bool closed = false;
    bool precise = false;
};

struct Batch {
    std::vector<Edge> edges;
    std::uint64_t cursor = 0;
    std::uint64_t generation = 0;
    std::uint64_t dropped = 0;
    std::wstring profile;
    bool available = false;
    bool precise = false;
    bool gap = false;
};

// Transport backlog only. A recording retains every consumed edge separately.
// Callers serialize access with their existing observation mutex.
class Buffer {
public:
    void append(Edge edge) {
        edge.cursor = ++cursor_;
        edges_.push_back(std::move(edge));
        if (edges_.size() > capacity) edges_.pop_front();
    }
    Batch read(std::uint64_t after) const {
        Batch result;
        result.cursor = cursor_;
        result.gap = after > cursor_ ||
            (!edges_.empty() && after < edges_.front().cursor - 1);
        const auto first = std::upper_bound(edges_.begin(), edges_.end(), after,
            [](std::uint64_t cursor, const Edge &edge) { return cursor < edge.cursor; });
        result.edges.assign(first, edges_.end());
        return result;
    }
    static constexpr std::size_t capacity = 16384;
private:
    std::deque<Edge> edges_;
    std::uint64_t cursor_ = 0;
};

} // namespace kiki::native::switch_history
