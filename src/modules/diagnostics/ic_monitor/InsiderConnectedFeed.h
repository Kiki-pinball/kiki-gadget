#pragma once

#include "../../runtime/host/RuntimeHostTypes.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace kiki::native::insider_connected {

inline constexpr std::size_t kMaximumFeedRows = 2000;

/* Tracks which runtime Insider Connected records the window has already
 * shown so each poll only appends new traffic. Clearing the view keeps the
 * cursor: cleared rows must not come back on the next poll. Only a new
 * session (a changed generation) rewinds the cursor. */
class Feed {
public:
    /* Returns true when the session changed and the feed was rewound. */
    bool observeSession(std::uint64_t generation);
    void clear();
    /* Appends new records and returns how many oldest rows were evicted to
     * stay within kMaximumFeedRows. */
    std::size_t append(const std::vector<RuntimeIcEvent> &next);
    void advance(std::uint64_t latestSequence);
    /* True when the runtime's bounded buffer dropped traffic newer than the
     * cursor, so the view has a gap it cannot fill. */
    bool rolledOut(std::uint64_t droppedBeforeSequence) const;

    std::uint64_t cursor() const { return cursor_; }
    const std::vector<RuntimeIcEvent> &events() const { return events_; }
    const RuntimeIcEvent *at(int index) const;

private:
    std::uint64_t observedGeneration_ = 0;
    std::uint64_t cursor_ = 0;
    std::vector<RuntimeIcEvent> events_;
};

}  // namespace kiki::native::insider_connected
