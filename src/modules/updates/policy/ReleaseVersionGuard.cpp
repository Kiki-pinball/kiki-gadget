#include "ReleaseVersionGuard.h"

namespace kiki::native::update_policy {

// Signed feeds already validate release_version, but the persisted
// high-water mark comes back from an editable config file, so every input
// goes through the strict parser in ReleaseVersion.h again.

FeedDecision classifyFeedReleaseVersion(const std::wstring &highestAccepted,
                                        const std::wstring &feedVersion) {
    if (highestAccepted.empty()) return FeedDecision::Allowed;
    return compareReleaseVersions(feedVersion, highestAccepted) ==
                   VersionOrder::Lower
               ? FeedDecision::Downgrade
               : FeedDecision::Allowed;
}

std::wstring effectiveHighWaterMark(const std::wstring &highestAccepted,
                                    const std::wstring &ownReleaseVersion) {
    if (!validReleaseVersion(ownReleaseVersion)) return highestAccepted;
    if (!validReleaseVersion(highestAccepted)) return ownReleaseVersion;
    return compareReleaseVersions(ownReleaseVersion, highestAccepted) ==
                   VersionOrder::Higher
               ? ownReleaseVersion
               : highestAccepted;
}

bool raisesHighWaterMark(const std::wstring &highestAccepted,
                         const std::wstring &acceptedVersion) {
    if (!validReleaseVersion(acceptedVersion)) return false;
    const VersionOrder order =
        compareReleaseVersions(acceptedVersion, highestAccepted);
    // Unknown here means the stored mark is empty or damaged; the first
    // parsable accepted release then becomes the new mark.
    return order == VersionOrder::Higher || order == VersionOrder::Unknown;
}

}  // namespace kiki::native::update_policy
