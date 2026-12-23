#pragma once

#include "KikiGadgetConstants.h"

namespace kiki::gadget_app {

inline constexpr wchar_t kRunningRomSettingNotice[] =
    L"Can't modify this setting when a ROM is running. Stop the ROM first.";

inline bool kikiOnlyGameCommand(int command) {
    switch (command) {
        case kMaintainMoveStorage: case kMaintainChooseRom: case kMaintainExtract: case kMaintainConfigureVpx:
        case kMaintainRepair: case kMaintainDebug: case kMaintainRuntimeOptions:
        case kMaintainVideoGstreamer: case kMaintainVideoDirect:
        case kMaintainSpike2Serialized: case kMaintainRomVersions:
        case kMaintainTopperKiki: case kMaintainOpenManual:
            return true;
        default: return false;
    }
}

inline bool gameSettingLockedDuringRom(int command) {
    switch (command) {
        case kMaintainTableType:
        case kMaintainChooseTable:
        case kMaintainAutomaticTable:
        case kMaintainRomVersions: case kMaintainTableUpdates:
        case kMaintainDriveTables:
        case kMaintainMoveStorage: case kMaintainChooseRom:
        case kMaintainExtract:
        case kMaintainConfigureVpx:
        case kMaintainRepair:
        case kMaintainDebug:
        case kMaintainRuntimeOptions:
        case kMaintainVideoGstreamer: case kMaintainVideoDirect:
        case kMaintainSpike2Serialized:
        case kMaintainRemove:
            return true;
        default:
            return false;
    }
}

}  // namespace kiki::gadget_app
