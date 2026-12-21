#pragma once
#include <vector>

namespace kiki::native::game_updates {
enum class Action {
    Check, Review, Components, SystemUpdates, Versions, Local, PinMame, Drive, Vps, LocalTables,
    Backglass, Topper, Artwork, Plugin, Vpx
};
struct Option { Action action; const wchar_t *label; };
struct Selection {
    bool kiki, independent, hasGameId, standalone, pinMame;
    bool installedSystem = false;
    bool sharedAccess = false;
    bool driveFolder = false;
};

inline std::vector<Option> options(Selection game) {
    using A = Action;
    std::vector<Option> result;
    if (game.sharedAccess) {
        result.push_back({A::Check, L"Check for table updates"});
        result.push_back({A::Review, L"Review updates"});
    }
    if (game.sharedAccess && game.installedSystem) result.push_back({A::SystemUpdates, L"Check for system updates"});
    else if (game.sharedAccess && game.independent) result.push_back({A::Components, L"Update game components"});
    if (game.kiki && game.hasGameId) result.push_back({A::Versions, L"Game and ROM versions"});
    if (game.kiki && !game.standalone) result.push_back({A::Local, L"Install from a local file"});
    if (game.pinMame) result.push_back({A::PinMame, L"PinMAME ROM"});
    if (game.sharedAccess && game.driveFolder) result.push_back({A::Drive, L"Tables from Google Drive"});
    result.insert(result.end(), {{A::Vps, L"Search VPS tables"},
        {A::LocalTables, L"Check local tables"}, {A::Backglass, L"Backglass"}, {A::Topper, L"Topper"},
        {A::Artwork, L"Game card artwork"}});
    if (game.kiki) result.push_back({A::Plugin, L"Kiki plugin and runtime (shared)"});
    result.push_back({A::Vpx, L"Visual Pinball (shared)"});
    return result;
}
} // namespace kiki::native::game_updates
