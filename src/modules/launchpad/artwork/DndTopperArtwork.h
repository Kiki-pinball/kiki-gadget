#pragma once

#include <string_view>

namespace kiki::native::artwork {

constexpr bool venomTopper(std::wstring_view profile) {
    const auto model = profile.substr(0, profile.find(L'/'));
    return model == L"VENOM_LE" || model == L"VENOM_PRO";
}

constexpr bool needsDndTopperPhotos(std::wstring_view profile) {
    return profile.substr(0, profile.find(L'/')) == L"DUNGEONS_AND_DRAGONS_LE";
}

// Match managed launch's automatic-source precedence. Explicit Kiki is a
// saved opt-in; an automatic choice needs the effective fitment toggle.
constexpr bool usesKikiTopper(std::wstring_view source, bool enabled,
                              bool videoInstalled, bool imageInstalled) {
    return source == L"kiki" || source == L"led" ||
           (source.empty() && enabled && !videoInstalled && !imageInstalled);
}

// Only a fitted, active Kiki topper can request background photos. A saved
// source alone must never start a download after fitment was switched off.
constexpr bool restoreDndPhotos(std::wstring_view profile, std::wstring_view source,
                                bool enabled, bool videoInstalled, bool imageInstalled) {
    return enabled && needsDndTopperPhotos(profile) &&
           usesKikiTopper(source, enabled, videoInstalled, imageInstalled);
}

}  // namespace kiki::native::artwork
