#pragma once

#include "modules/updates/policy/ReleaseVersion.h"

#include <algorithm>
#include <cctype>
#include <cwctype>
#include <optional>
#include <regex>
#include <string>
#include <vector>

namespace kiki::native::update_availability {

enum class Kind { Gadget, Plugin, Spreadsheet, Drive };
struct Offer {
    Kind kind = Kind::Gadget;
    std::wstring identity, revision, title, detail, url, gameDirectory, tableFile;
};

inline std::wstring folded(std::wstring text) {
    for (auto &c : text) c = std::towlower(c);
    text.erase(std::remove_if(text.begin(), text.end(), [](wchar_t c) { return !std::iswalnum(c); }), text.end());
    return text;
}

// Table and VPS release numbers such as "v1.2.3". Gadget versions use
// newerGadget below.
inline std::optional<std::vector<unsigned long>> version(std::wstring text) {
    if (!text.empty() && (text.front() == L'v' || text.front() == L'V')) text.erase(0, 1);
    if (text.empty()) return {};
    std::vector<unsigned long> result;
    size_t begin = 0;
    while (begin < text.size()) {
        auto end = text.find(L'.', begin);
        if (end == text.npos) end = text.size();
        const auto part = text.substr(begin, end - begin);
        if (part.empty() || part.size() > 8 || !std::all_of(part.begin(), part.end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; })) return {};
        result.push_back(std::stoul(part));
        if (result.size() > 8 || end + 1 == text.size()) return {};
        begin = end + 1;
    }
    return result;
}

inline bool newer(const std::wstring &offered, const std::wstring &installed) {
    auto a = version(offered), b = version(installed);
    if (!a || !b) return false;
    const auto count = std::max(a->size(), b->size());
    a->resize(count); b->resize(count);
    return *a > *b;
}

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

struct NamedVersion { std::wstring number, family; };
inline NamedVersion namedVersion(std::wstring name) {
    if (name.size() > 4 && folded(name.substr(name.size()-4)) == L"vpx") name.resize(name.size()-4);
    static const std::wregex pattern(LR"((^|[^a-zA-Z0-9])([vV]?)([0-9]+\.[0-9]+(?:\.[0-9]+)*)(?=$|[^a-zA-Z0-9.]))");
    NamedVersion result;
    for (std::wsregex_iterator at(name.begin(), name.end(), pattern), end; at != end; ++at) {
        const auto &match = *at;
        auto family = name;
        const auto start = static_cast<size_t>(match.position(2));
        family.erase(start, match.length(2) + match.length(3));
        result = {match.str(3), folded(family)};
    }
    return result;
}

// Names alone only establish an update within the same release family. A
// different author/edition/mod is a different table, even with a larger number.
inline bool newerTableName(const std::wstring &offered, const std::wstring &installed) {
    const auto a = namedVersion(offered), b = namedVersion(installed);
    return !a.family.empty() && a.family == b.family && newer(a.number, b.number);
}

inline bool remoteRevisionChanged(const std::string &local, const std::string &baseline, const std::string &remote) {
    return !baseline.empty() && local == baseline && !remote.empty() && remote != baseline;
}

inline std::wstring dismissalToken(const Offer &offer) {
    const auto field = [](const std::wstring &s) { return std::to_wstring(s.size()) + L":" + s; };
    return std::to_wstring(static_cast<int>(offer.kind)) + L":" + field(offer.identity) + field(offer.revision);
}

inline bool forGame(const Offer &offer, const std::wstring &directory) {
    return !directory.empty() && _wcsicmp(offer.gameDirectory.c_str(), directory.c_str()) == 0;
}

inline void removeCompleted(std::vector<Offer> &offers, Kind kind,
    const std::wstring &identity, const std::wstring &revision) {
    if (identity.empty() || revision.empty()) return;
    offers.erase(std::remove_if(offers.begin(),offers.end(),[&](const Offer &offer) {
        return offer.kind == kind && offer.identity == identity && offer.revision == revision;
    }),offers.end());
}

// Drive can replace the same filename or publish a new versioned filename.
// Only a verified installed file satisfies an offer; unrelated downloads do not.
inline bool installedDriveTable(const Offer &offer, const std::wstring &directory,
    const std::wstring &name, const std::wstring &sha1) {
    if (offer.kind != Kind::Drive || !forGame(offer,directory)) return false;
    const auto separator=offer.revision.find(L'|');
    return separator == std::wstring::npos
        ? !sha1.empty() && offer.revision == sha1
        : _wcsicmp(offer.revision.substr(separator+1).c_str(),name.c_str()) == 0;
}

} // namespace kiki::native::update_availability
