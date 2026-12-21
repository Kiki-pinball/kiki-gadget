#pragma once

#include "SelectedGamePreparation.h"
#include "modules/runtime/packages/SystemTableSetup.h"
#include "modules/runtime/packages/NativeGamePackage.h"

namespace kiki::gadget_app {

inline bool prepareNativeSystemGame(const std::filesystem::path &root,
                                    SelectedGamePreparationResult &result) {
    if (!kiki::native::systems::hasNativeGame(root)) return false;
    kiki::native::systems::NativeGamePackage package;
    result.savesReady = kiki::native::systems::inspectNativeGame(root, false, &package, &result.error);
    if (result.savesReady) {
        result.profileId = package.launch.profile;
        result.toolSettings.profileId = package.launch.profile;
        result.toolSettings.sysrootPath = root.wstring();
        result.toolSettings.gamePath = (root / package.payload).wstring();
    }
    return true;
}

// A separate system owns its saves. Complete the selection handoff without
// inventing a Stern profile/state path or running Stern save migration.
inline bool prepareInstalledSystemGame(const std::filesystem::path &table,
                                      SelectedGamePreparationResult &result) {
    if (!kiki::native::systems::hasTableInstallation(table)) return false;
    const auto readiness = kiki::native::systems::gameReadiness(table);
    result.savesReady = readiness.game;
    result.toolSettings.profileId = readiness.profile;
    if (result.savesReady)
        result.logLines.push_back(L"[selection] system game data ready: " + table.wstring());
    else
        result.error = L"The selected system game's files or table binding are incomplete. "
            L"Use Table Setup to check its installed game and system package.";
    return true;
}

} // namespace kiki::gadget_app
