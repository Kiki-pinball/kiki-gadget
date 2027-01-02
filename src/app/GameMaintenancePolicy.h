#pragma once

#include "KikiGadgetConstants.h"

namespace kiki::gadget_app {

inline constexpr wchar_t kRunningRomSettingNotice[] =
    L"Can't modify this setting when a ROM is running. Stop the ROM first.";

inline constexpr bool kikiOnlyGameCommand(int command) {
    switch (command) {
        case kMaintainMoveStorage: case kMaintainChooseRom: case kMaintainConfigureVpx:
        case kMaintainRepair: case kMaintainDebug: case kMaintainRuntimeOptions:
        case kMaintainSpike2Serialized: case kMaintainRomVersions:
        case kMaintainTopperKiki: case kMaintainOpenManual:
            return true;
        default: return false;
    }
}

inline constexpr bool gameSettingLockedDuringRom(int command) {
    switch (command) {
        case kMaintainTableType:
        case kMaintainChooseTable:
        case kMaintainAutomaticTable:
        case kMaintainRomVersions:
        case kMaintainDriveTables:
        case kMaintainMoveStorage: case kMaintainChooseRom:
        case kMaintainExtract:
        case kMaintainConfigureVpx:
        case kMaintainRepair:
        case kMaintainDebug:
        case kMaintainRuntimeOptions:
        case kMaintainSpike2Serialized:
        case kMaintainRemove:
            return true;
        default:
            return false;
    }
}

// An existing table can receive game files before its script is ported.
static_assert(!kikiOnlyGameCommand(kMaintainExtract) && gameSettingLockedDuringRom(kMaintainExtract));
static_assert(kikiOnlyGameCommand(kMaintainChooseRom));

}  // namespace kiki::gadget_app
