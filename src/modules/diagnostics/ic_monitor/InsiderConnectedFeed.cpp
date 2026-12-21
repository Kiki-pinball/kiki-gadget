#include "InsiderConnectedFeed.h"

namespace kiki::native::insider_connected {

bool Feed::observeSession(std::uint64_t generation) {
    if (generation == observedGeneration_) return false;
    observedGeneration_ = generation;
    cursor_ = 0;
    events_.clear();
    return true;
}

void Feed::clear() {
    events_.clear();
}

std::size_t Feed::append(const std::vector<RuntimeIcEvent> &next) {
    events_.insert(events_.end(), next.begin(), next.end());
    if (events_.size() <= kMaximumFeedRows) return 0;
    const std::size_t evicted = events_.size() - kMaximumFeedRows;
    events_.erase(events_.begin(),
                  events_.begin() + static_cast<std::ptrdiff_t>(evicted));
    return evicted;
}

void Feed::advance(std::uint64_t latestSequence) {
    cursor_ = latestSequence;
}

bool Feed::rolledOut(std::uint64_t droppedBeforeSequence) const {
    return droppedBeforeSequence && cursor_ && cursor_ < droppedBeforeSequence;
}

const RuntimeIcEvent *Feed::at(int index) const {
    if (index < 0 || static_cast<std::size_t>(index) >= events_.size())
        return nullptr;
    return &events_[static_cast<std::size_t>(index)];
}

}  // namespace kiki::native::insider_connected
