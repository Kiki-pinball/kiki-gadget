#pragma once

#include "modules/updates/policy/ReleaseVersion.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace kiki::native::update_availability {

enum class Kind { Gadget, Plugin };
struct Offer {
    Kind kind = Kind::Gadget;
    std::wstring identity, revision;
};

// Gadget release versions, pre-releases included ("1.0.0-alpha1" is older
// than "1.0.0"). False when either side is unparsable.
inline bool newerGadget(const std::wstring &offered, const std::wstring &installed) {
    return update_policy::newerRelease(offered, installed);
}

inline bool componentNeedsUpdate(const std::string &id, const std::string &installedHash,
    const std::string &offeredHash, const std::wstring &release, const std::wstring &runningVersion) {
    if (installedHash == offeredHash) return false;
    // A rebuild of the same Gadget version is not a newer release. Hashes
    // still authenticate replacements, but do not establish version ordering.
    return id != "kiki-gadget" || newerGadget(release, runningVersion);
}

inline bool comparePackageFile(std::string name) {
    std::transform(name.begin(), name.end(), name.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return name != "plugin.cfg" && name != "sha256sums";
}

inline void removePluginOffers(std::vector<Offer> &offers, const std::wstring &identity) {
    // Checking/installing the current package supersedes any older snapshot
    // for this installation, including offers captured before a feed refresh.
    offers.erase(std::remove_if(offers.begin(), offers.end(), [&](const Offer &offer) {
        return offer.kind == Kind::Plugin && offer.identity == identity;
    }), offers.end());
}

inline std::wstring dismissalToken(const Offer &offer) {
    const auto field = [](const std::wstring &s) { return std::to_wstring(s.size()) + L":" + s; };
    return std::to_wstring(static_cast<int>(offer.kind)) + L":" + field(offer.identity) + field(offer.revision);
}

inline void removeCompleted(std::vector<Offer> &offers, Kind kind,
    const std::wstring &identity, const std::wstring &revision) {
    if (identity.empty() || revision.empty()) return;
    offers.erase(std::remove_if(offers.begin(),offers.end(),[&](const Offer &offer) {
        return offer.kind == kind && offer.identity == identity && offer.revision == revision;
    }),offers.end());
}

} // namespace kiki::native::update_availability
