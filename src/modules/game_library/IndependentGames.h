#pragma once
#include "stern/SternReleaseCatalog.h"
#include <cwctype>

namespace kiki::native::game_catalog {
struct IndependentGame {
    std::wstring_view id;
    std::wstring_view shortId;
    stern::Release release;
    unsigned secondDisplayRotation = 0;
};

// Shared by installation naming, setup suggestions and manual lookup.
inline const std::vector<IndependentGame> &independentGames() {
    static const std::vector<IndependentGame> games{
    };
    return games;
}

inline const IndependentGame *findIndependentGame(std::wstring_view profileOrId) {
    std::wstring id(profileOrId.substr(0, profileOrId.find(L'/')));
    for (auto &c : id) c = static_cast<wchar_t>(std::towlower(c));
    for (const auto &game : independentGames())
        if (id == game.id || (!game.shortId.empty() && id == game.shortId)) return &game;
    return nullptr;
}
} // namespace kiki::native::game_catalog
