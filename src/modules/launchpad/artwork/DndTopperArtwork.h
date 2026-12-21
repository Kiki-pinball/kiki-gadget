#pragma once

#include <string_view>

namespace kiki::native::artwork {

inline bool needsDndTopperPhotos(std::wstring_view profile) {
    return profile.substr(0, profile.find(L'/')) == L"DUNGEONS_AND_DRAGONS_LE";
}

// Match managed launch's automatic-source precedence. Explicit Kiki is a
// saved opt-in; an automatic choice needs the effective fitment toggle.
inline bool usesKikiTopper(std::wstring_view source, bool enabled,
                          bool videoInstalled, bool imageInstalled) {
    return source == L"kiki" || source == L"led" ||
           (source.empty() && enabled && !videoInstalled && !imageInstalled);
}

}  // namespace kiki::native::artwork
