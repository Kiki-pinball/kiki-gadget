#pragma once

// The one gate in front of every signed update feed request: the manual update
// check, the background update check and the VPX package setup. An edition
// without public updates never requests a feed, whatever a setting, the command
// line or a build option names.

#include "core/ProductEdition.h"
#include "modules/updates/download/Download.h"
#include "RuntimeUpdates.h"
#include "PipelineBuild.h"

#include <cstdint>
#include <string>

namespace kiki::native::feed_access {

inline constexpr wchar_t kUnavailable[] =
    L"Signed update feeds are unavailable in this edition. No request was made and no files were changed.";

inline bool permitted() { return kiki::product::edition.publicUpdates; }

// A feed setting as this edition may use it: empty when feeds are unavailable.
inline std::wstring usable(const std::wstring &feed) {
    if (!permitted()) return {};
    return runtime_updates::isPublicFeed(feed) ? runtime_updates::publicFeed : feed;
}

inline bool download(const std::wstring &url, std::uint64_t maximumBytes, std::string *body, std::wstring *error,
                     const pipeline::Build *release = nullptr) {
    if (!permitted()) {
        if (body) body->clear();
        if (error) *error = kUnavailable;
        return false;
    }
    if (runtime_updates::isPublicFeed(url)) {
        // The normal update check already selected a GitHub release. Setup can run independently.
        pipeline::Build latest;
        if (!release && pipeline::latestPublicBuild(latest, std::atomic<bool>{false})) release = &latest;
        if (release && !release->version.empty()) {
            const auto &version = release->version;
            const auto feed = runtime_updates::developerFeedPrefix + std::wstring(version.begin(), version.end()) + L".json";
            if (downloadHttpsBytes(feed, maximumBytes, body, error)) return true;
            if (error) error->clear();
        }
        // Older releases only have the original feed. Signature checks stay with the caller.
    }
    return downloadHttpsBytes(usable(url), maximumBytes, body, error);
}

}  // namespace kiki::native::feed_access
