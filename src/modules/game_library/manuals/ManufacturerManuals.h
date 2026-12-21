#pragma once
#include "../stern/SternGameCode.h"
#include "../IndependentGames.h"
#include <cwctype>

namespace kiki::native::manuals {
// Public manufacturer downloads, mirrored and verified 2026-12-09.
inline const std::vector<stern::ManualLink> &independentCatalog() {
    static const std::vector<stern::ManualLink> rows{
    };
    return rows;
}
inline const stern::ManualLink *find(std::wstring_view title, std::wstring_view edition) {
    auto key = [](std::wstring_view name) {
        std::wstring result;
        for (auto c : name) if (std::iswalnum(c)) result += static_cast<wchar_t>(std::towlower(c));
        return result;
    };
    const auto wanted = key(title);
    for (const auto &manual : independentCatalog()) {
        const auto name = key(manual.title);
        if (name == wanted) return &manual;
        for (const auto &game : game_catalog::independentGames()) {
            if (game.release.title != manual.title) continue;
            const auto suffix = key(game.release.edition);
            if (wanted == name + suffix) return &manual;
            for (const auto &alias : game.release.aliases)
                if (wanted == key(alias) || wanted == key(alias) + suffix) return &manual;
        }
    }
    return stern::findManual(title, edition);
}

inline const stern::ManualLink *findForGame(std::wstring_view profileOrGameId,
                                          std::wstring_view title,
                                          std::wstring_view edition) {
    // Native games need no Stern catalog entry or particular library display name.
    if (const auto *game = game_catalog::findIndependentGame(profileOrGameId))
        return find(game->release.title, edition);
    return find(title, edition);
}
} // namespace kiki::native::manuals
