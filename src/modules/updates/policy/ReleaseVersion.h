#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace kiki::native::update_policy {

// Gadget release versions: one or more numeric core segments separated by
// single dots, optionally followed by "-" and a pre-release made of
// dot-separated identifiers of ASCII letters, digits and hyphens, for
// example "0.294", "1.0.0" or "1.0.0-alpha1". A numeric pre-release
// identifier has no leading zero. Build metadata ("+...") is not accepted.
//
// Feeds, the persisted high-water mark and the running build all go through
// this parser. Parsing is strict: any deviation makes the version
// unparsable instead of silently comparing wrong.
struct ReleaseVersion {
    std::vector<std::uint64_t> core;
    std::vector<std::string> prerelease;
};

enum class VersionOrder { Lower, Equal, Higher, Unknown };

namespace release_version_detail {

template <typename Char>
bool parse(const Char *at, const Char *end, ReleaseVersion *version) {
    ReleaseVersion parsed;
    for (;;) {
        std::uint64_t value = 0;
        std::size_t digits = 0;
        for (; at != end && *at >= '0' && *at <= '9'; ++at) {
            if (++digits > 19) return false;  // Would overflow 64-bit math.
            value = value * 10 + static_cast<std::uint64_t>(*at - '0');
        }
        if (!digits) return false;
        parsed.core.push_back(value);
        if (at == end || *at != '.') break;
        ++at;
    }
    if (at != end) {
        if (*at != '-') return false;
        ++at;
        for (;;) {
            std::string identifier;
            bool numeric = true;
            for (; at != end && *at != '.'; ++at) {
                const Char character = *at;
                const bool digit = character >= '0' && character <= '9';
                if (!digit && !(character >= 'a' && character <= 'z') &&
                    !(character >= 'A' && character <= 'Z') && character != '-')
                    return false;
                numeric = numeric && digit;
                identifier.push_back(static_cast<char>(character));
            }
            if (identifier.empty() ||
                (numeric && identifier.size() > 1 && identifier.front() == '0'))
                return false;
            parsed.prerelease.push_back(std::move(identifier));
            if (at == end) break;
            ++at;
        }
    }
    if (version) *version = std::move(parsed);
    return true;
}

inline bool numericIdentifier(const std::string &identifier) {
    for (const char character : identifier)
        if (character < '0' || character > '9') return false;
    return true;
}

// Digits-only identifiers compare numerically (they have no leading zero, so
// by length first), others by ASCII order; numeric sorts before alphanumeric.
inline int compareIdentifiers(const std::string &left, const std::string &right) {
    const bool leftNumeric = numericIdentifier(left);
    const bool rightNumeric = numericIdentifier(right);
    if (leftNumeric != rightNumeric) return leftNumeric ? -1 : 1;
    if (leftNumeric && left.size() != right.size())
        return left.size() < right.size() ? -1 : 1;
    const int order = left.compare(right);
    return order < 0 ? -1 : order > 0 ? 1 : 0;
}

}  // namespace release_version_detail

inline bool parseReleaseVersion(std::string_view text, ReleaseVersion *version) {
    return release_version_detail::parse(text.data(), text.data() + text.size(), version);
}

inline bool parseReleaseVersion(std::wstring_view text, ReleaseVersion *version) {
    return release_version_detail::parse(text.data(), text.data() + text.size(), version);
}

inline bool validReleaseVersion(std::string_view text) {
    return parseReleaseVersion(text, nullptr);
}

inline bool validReleaseVersion(std::wstring_view text) {
    return parseReleaseVersion(text, nullptr);
}

// Semantic Versioning order. Core segments compare numerically and missing
// trailing segments count as zero, so "0.118" and "0.118.0" are Equal and
// "1.2" is Lower than "1.10". With equal cores a pre-release is Lower than
// the release ("1.0.0-alpha1" < "1.0.0"); two pre-releases compare
// identifier by identifier, and a shorter list that matches so far is Lower.
inline VersionOrder compareReleaseVersions(const ReleaseVersion &left,
                                           const ReleaseVersion &right) {
    const std::size_t count = std::max(left.core.size(), right.core.size());
    for (std::size_t index = 0; index < count; ++index) {
        const std::uint64_t leftValue = index < left.core.size() ? left.core[index] : 0;
        const std::uint64_t rightValue = index < right.core.size() ? right.core[index] : 0;
        if (leftValue < rightValue) return VersionOrder::Lower;
        if (leftValue > rightValue) return VersionOrder::Higher;
    }
    if (left.prerelease.empty() || right.prerelease.empty()) {
        if (left.prerelease.empty() == right.prerelease.empty()) return VersionOrder::Equal;
        return left.prerelease.empty() ? VersionOrder::Higher : VersionOrder::Lower;
    }
    const std::size_t shared = std::min(left.prerelease.size(), right.prerelease.size());
    for (std::size_t index = 0; index < shared; ++index) {
        const int order = release_version_detail::compareIdentifiers(
            left.prerelease[index], right.prerelease[index]);
        if (order) return order < 0 ? VersionOrder::Lower : VersionOrder::Higher;
    }
    if (left.prerelease.size() == right.prerelease.size()) return VersionOrder::Equal;
    return left.prerelease.size() < right.prerelease.size() ? VersionOrder::Lower
                                                            : VersionOrder::Higher;
}

// Returns Unknown when either side is unparsable, so a malformed input can
// never be mistaken for an older or newer release.
inline VersionOrder compareReleaseVersions(std::wstring_view left, std::wstring_view right) {
    ReleaseVersion leftVersion, rightVersion;
    if (!parseReleaseVersion(left, &leftVersion) || !parseReleaseVersion(right, &rightVersion))
        return VersionOrder::Unknown;
    return compareReleaseVersions(leftVersion, rightVersion);
}

inline VersionOrder compareReleaseVersions(std::string_view left, std::string_view right) {
    ReleaseVersion leftVersion, rightVersion;
    if (!parseReleaseVersion(left, &leftVersion) || !parseReleaseVersion(right, &rightVersion))
        return VersionOrder::Unknown;
    return compareReleaseVersions(leftVersion, rightVersion);
}

// True only when offered is a parsable release strictly above installed.
inline bool newerRelease(std::wstring_view offered, std::wstring_view installed) {
    return compareReleaseVersions(offered, installed) == VersionOrder::Higher;
}

}  // namespace kiki::native::update_policy
