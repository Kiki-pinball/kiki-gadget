#include "KikiGadgetOperations.h"

namespace kiki::gadget_app {

bool isMaintenanceCommand(int id) {
    switch (id) {
        case kToggleUpdateNotifications:
        case kToggleTableUpdateNotifications:
        case kMaintainRename: case kMaintainFavorite:
        case kMaintainChooseArtwork: case kMaintainRemoveArtwork: case kMaintainFindArtwork:
        case kMaintainOpenFolder: case kMaintainChooseTable: case kMaintainAutomaticTable:
        case kMaintainMoveStorage: case kTroubleStorageDefaults: case kMaintainChooseRom: case kMaintainExtract:
        case kMaintainConfigureVpx: case kMaintainRepair:
        case kMaintainDebug: case kMaintainRuntimeOptions:
        case kMaintainVideoGstreamer: case kMaintainVideoDirect:
        case kMaintainSpike2Serialized: case kMaintainRadiumScenes: case kMaintainGameUpdates:
        case kMaintainRemove: case kMaintainOpenManual:
        case kMaintainBackglass: case kMaintainTopper:
        case kMaintainBugs: case kMaintainDriveTables: case kMaintainTableType: case kMaintainTableAuthoring:
        case kTroubleRotateDisplay: case kTroubleDisplayScaling:
        case kTroubleDownloadAccounts:
        case kTroubleTableCompanions:
        case IdOpenLibrary: case IdLibrarySetup: case IdInstallPluginZip:
        case IdSimpleGuidedSetup:
        case IdSimpleTroubleshooting: case kTroubleChangeVpx:
        case kTroubleChangeTables: case kTroubleChangeRuntime:
        case kTroubleRepairVpx: case kTroubleChangeMinimize:
        case kTroubleRuntimeOptions: case IdSimpleTablesBrowse:
        case kTroubleOpenData: case kTroubleClearData: case kTroubleOpenLog:
        case kTroubleOpenVpxIni:
        case kTroubleOptions: case kTroubleKeybindings: case kSystemPackages:
        case kConvertLegacyLibrary:
        case IdSimpleRefresh: case IdSimpleRuntimeBrowse:
        case IdSimpleDebugLogs: case IdSimpleOpenLogs:
            return true;
        default: return false;
    }
}

bool isLaunchpadCommand(int id) {
    return id == IdSimpleDisplayScaling || id == IdSimpleDisplayOrientation || id == IdSimpleUpdate || id == IdSimplePaletteToggle ||
           id == IdSimpleGamesTab ||
           id == IdSimpleIcTab ||
           (paletteNameForControl(id) != nullptr) ||
           id == IdSimpleWindowMinimize || id == IdSimpleWindowMaximize ||
           id == IdSimpleWindowClose;
}

}  // namespace kiki::gadget_app
