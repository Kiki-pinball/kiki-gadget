#pragma once

#include "modules/runtime/sessions/ManagedVpxSession.h"
#include "modules/game_import/archive/rom_set/RomEdition.h"

namespace kiki::gadget_app {

struct GamePreparationPaths {
    std::wstring profile, state;
    bool forTable = false;
    bool useSelectedRom = false;

    // Run ROM and VPX share saves for an exact profile. A card alias
    // (turtles_pro) must not seed a second state beside tmnt_pro.
    void useMatchingTableState(kiki::native::LaunchSettings &settings) const {
        if (forTable && !state.empty() && _wcsicmp(profile.c_str(), settings.profileId.c_str()) == 0)
            settings.statePath = state;
    }
};

inline GamePreparationPaths gamePreparationPaths(
    const std::wstring &tableFile, const std::wstring &tableProfile,
    const kiki::native::LaunchSettings &rootSettings) {
    using namespace kiki::native::managed_vpx;
    const auto profile = tableFile.empty() ? std::wstring()
        : resolvedTableProfileId(tableFile, tableProfile);
    if (!profile.empty()) {
        const bool useSelectedRom = _wcsicmp(profile.c_str(), rootSettings.profileId.c_str()) == 0 &&
            native::rom_set::isModifiedSet(rootSettings.gamePath);
        return {profile, resolvedTableStatePath(tableFile, profile), true, useSelectedRom};
    }
    // A ROM selected for authoring does not configure the table. In particular,
    // profile aliases and normalized versions need not name its actual folder.
    return {rootSettings.profileId, rootSettings.statePath, false};
}

} // namespace kiki::gadget_app
