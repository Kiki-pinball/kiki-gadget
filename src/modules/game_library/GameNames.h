#pragma once
#include "stern/SternReleaseCatalog.h"
#include "IndependentGames.h"
#include <algorithm>
#include <cwctype>
#include <string>
#include <string_view>

namespace kiki::native::game_names {
// User-facing installation names. Stable game/profile IDs and existing paths
// are deliberately unchanged when presentation is corrected.
inline std::wstring canonical(std::wstring_view id, std::wstring_view title = {}, std::wstring_view edition = {}) {
    std::wstring key(id);
    std::transform(key.begin(), key.end(), key.begin(), towlower);
    if (const auto *game = game_catalog::findIndependentGame(key))
        return stern::displayName(game->release);
    std::wstring proposed(title);
    if (!edition.empty()) proposed += L" " + std::wstring(edition == L"Pre" ? L"Premium" : edition);
    if (!proposed.empty()) {
        const auto name = stern::displayNameForExactReleaseMatch(proposed);
        if (!name.empty()) return name;
    }
    const auto name = stern::displayNameForExactReleaseMatch(id);
    return name.empty() ? proposed : name;
}
}
