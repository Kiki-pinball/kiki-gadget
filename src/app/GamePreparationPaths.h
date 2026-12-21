#pragma once

#include "modules/runtime/sessions/ManagedVpxSession.h"

namespace kiki::gadget_app {

struct GamePreparationPaths {
    std::wstring profile, state, image;
    bool forTable = false;

    // Run ROM and VPX share saves for an exact profile. A card alias
    // (turtles_pro) must not seed a second state beside tmnt_pro.
    void useMatchingTableState(kiki::native::LaunchSettings &settings) const {
        if (forTable && !state.empty() && _wcsicmp(profile.c_str(), settings.profileId.c_str()) == 0)
            settings.statePath = state;
    }
};

inline GamePreparationPaths gamePreparationPaths(
    const std::wstring &tableFile, const std::wstring &tableProfile,
    const std::wstring &selectedRoot, const kiki::native::LaunchSettings &rootSettings,
    const std::vector<kiki::native::rom_launch::RuntimeProfileCatalogEntry> &profiles = {}) {
    using namespace kiki::native::managed_vpx;
    const auto profile = tableFile.empty() ? std::wstring()
        : resolvedTableProfileId(tableFile, tableProfile);
    if (!profile.empty())
        return {profile, resolvedTableStatePath(tableFile, profile),
            resolvedTableImagePath(tableFile, profile, profiles), true};
    // A ROM selected for authoring does not configure the table. In particular,
    // profile aliases and normalized versions need not name its actual folder.
    return {rootSettings.profileId, rootSettings.statePath, selectedRoot, false};
}

} // namespace kiki::gadget_app
