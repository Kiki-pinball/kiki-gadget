#pragma once

#include "ReleaseVersion.h"

#include <string>

namespace kiki::native::update_policy {

enum class FeedDecision { Allowed, Downgrade };

// Downgrade protection for verified signed feeds: only a feed whose
// release version is strictly lower than the highest release this
// installation has already accepted classifies as Downgrade. An empty
// high-water mark (first run), an equal or higher release, and any
// unparsable version all classify as Allowed.
FeedDecision classifyFeedReleaseVersion(const std::wstring &highestAccepted,
                                        const std::wstring &feedVersion);

// True when acceptedVersion should replace highestAccepted as the
// persisted high-water mark: the first parsable release seen, or a
// strictly higher one. An unparsable acceptedVersion never raises the
// mark, and the mark is never lowered.
bool raisesHighWaterMark(const std::wstring &highestAccepted,
                         const std::wstring &acceptedVersion);

// The mark downgrade decisions compare against: the higher of the persisted
// mark and this build's own compiled-in release version. A fresh
// installation with an empty config therefore still refuses feeds older
// than the running build. An unparsable own version (a development build)
// contributes nothing.
std::wstring effectiveHighWaterMark(const std::wstring &highestAccepted,
                                    const std::wstring &ownReleaseVersion);

}  // namespace kiki::native::update_policy
