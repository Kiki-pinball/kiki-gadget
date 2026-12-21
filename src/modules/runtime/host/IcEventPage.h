#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

namespace kiki::native::ic_events {

// The runtime reports the head of the entire ring even for a partial read.
// Return only the cursor consumed by this page. Never index beyond the caller's
// fixed buffer, advance on an empty partial result, or rewind a live view.
template<class Events>
std::optional<std::uint64_t> pageCursor(std::uint64_t after, std::uint64_t head,
                                        const Events &events, std::size_t count,
                                        bool partial) {
    if (count > events.size() || head < after ||
        (!count && (partial || head != after))) return {};
    auto cursor = after;
    for (std::size_t i = 0; i < count; ++i) {
        const auto sequence = events[i].sequence;
        if (sequence <= cursor || sequence > head) return {};
        cursor = sequence;
    }
    return cursor;
}

}  // namespace kiki::native::ic_events
