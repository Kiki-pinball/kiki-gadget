#pragma once

#include "KikiGadgetDependencies.h"
#include "MainWindowIdentity.h"

namespace kiki::gadget_app {

enum class UpdateChoice {
    Gadget,
    VpxSupport,
    VisualPinball,
};

constexpr wchar_t kWindowClass[] = L"KikiGadgetWindow";
constexpr wchar_t kDetailClass[] = L"KikiGadgetInsetDetail";
constexpr wchar_t kReleaseNotesClass[] = L"KikiGadgetReleaseNotes";
constexpr wchar_t kAddGameSourceClass[] = L"KikiGadgetAddGameSource";
constexpr wchar_t kGameGalleryClass[] = L"KikiGadgetGameGallery";
constexpr UINT kAutoStartMessage = WM_APP + 1;
constexpr UINT kUpdateWorkFinishedMessage = WM_APP + 4;
constexpr UINT kShowReleaseNotesMessage = WM_APP + 5;
constexpr UINT kVpxSetupStatusMessage = WM_APP + 8;
constexpr UINT kVpxSetupFinishedMessage = WM_APP + 9;
constexpr UINT kExtractionProgressMessage = WM_APP + 10;
constexpr UINT kExtractionFinishedMessage = WM_APP + 11;
constexpr UINT kTrayIconMessage = WM_APP + 12;
constexpr UINT kUpdateProgressMessage = WM_APP + 13;
constexpr UINT kLoginKeyMessage = WM_APP + 14;
constexpr UINT kArtworkProgressMessage = WM_APP + 15;
constexpr UINT kArtworkFinishedMessage = WM_APP + 16;
constexpr UINT kTableScriptFinishedMessage = WM_APP + 17;
/* lParam: a heap std::wstring of stale sign-in notices, possibly empty. */
constexpr UINT kForumSessionsRefreshedMessage = WM_APP + 18;
// WM_APP + 20, + 21 and + 23 belong to workspace/WorkspaceWindows.h.
constexpr UINT kNodeLcdProgressMessage = WM_APP + 24;
constexpr UINT kNodeLcdFinishedMessage = WM_APP + 25;
constexpr UINT kTrayIconId = 1;
constexpr UINT_PTR kPollTimer = 1;
constexpr UINT_PTR kTapTimer = 2;
constexpr UINT_PTR kQualificationStopTimer = 3;
constexpr UINT_PTR kCloseWatchdogTimer = 0x4b43;
constexpr UINT_PTR kGuidedSetupGlowTimer = 4;
constexpr UINT_PTR kVpxNextStepTimer = 5;
/* How long to wait before trying the login scanner's port again. */
constexpr unsigned kLoginScannerRetryMilliseconds = 5000;

enum ControlId {
    IdGame = 100,
    IdGameBrowse,
    IdSysroot,
    IdSysrootBrowse,
    IdState,
    IdStateBrowse,
    IdProfile,
    IdRuntime,
    IdRuntimeBrowse,
    IdOpenH264,
    IdOpenH264Browse,
    IdVideoDecode,
    IdStart,
    IdStop,
    IdOpenLogs,
    IdDiscover,
    IdSwitch,
    IdSwitchTap,
    IdSwitchClose,
    IdSwitchOpen,
    IdQuickStart,
    IdQuickCoin,
    IdQuickService,
    IdQuickBack,
    IdQuickLeftFlipper,
    IdQuickRightFlipper,
    IdStatus,
    IdDisplay,
    IdHomeSummary = 200,
    IdHomeRefresh,
    IdGamesLibrary,
    IdGamesLibraryBrowse,
    IdGamesTables,
    IdGamesTablesBrowse,
    IdGamesScan,
    IdGamesList,
    IdGamesDetail,
    IdGamesScaffold,
    IdGamesReveal,
    IdGamesRepairSidecar,
    IdGamesRestore,
    IdUpdateFeed,
    IdUpdateSave,
    IdUpdateCheck,
    IdUpdateApply,
    IdUpdateStatus,
    IdToolsPath,
    IdToolsPathBrowse,
    IdToolsInspectRoot,
    IdToolsInspectLibrary,
    IdToolsOpenLogs,
    IdToolsOutput,
    IdPublisherKey,
    IdPublisherKeyBrowse,
    IdSimpleTablesLabel = 400,
    IdSimpleTablesRoot,
    IdSimpleTablesBrowse,
    IdSimpleRefresh,
    IdSimpleTableList,
    IdSimpleTableDetail,
    IdSimplePlay,
    IdSimpleRunRom,
    IdSimplePalette,
    IdSimpleVpxStatus,
    IdSimpleVpxBrowse,
    IdSimpleRomMode,
    IdSimpleRomWidth,
    IdSimpleRomHeight,
    IdRetiredManualAttach, // preserve subsequent command ids
    IdSimpleTableFileBrowse,
    IdSimpleRomRootBrowse,
    IdSimpleAddGameCard,
    IdSimpleUpdate,
    IdSimplePaletteToggle,
    IdSimplePalettePurple,
    IdSimplePaletteGold,
    IdSimplePaletteTeal,
    IdSimpleWindowMinimize,
    IdSimpleWindowMaximize,
    IdSimpleWindowClose,
    IdSimpleRuntimeBrowse,
    IdSimpleDebugLogs,
    IdSimpleRuntimeOptions,
    IdSimpleOpenLogs,
    IdSimpleIcTab,
    IdSimpleGuidedSetup,
    IdSimpleGallerySmaller,
    IdSimpleGalleryFit,
    IdSimpleGalleryLarger,
    IdSimpleMoreInfo,
    IdSimpleTroubleshooting,
    IdSimpleGamesTab,
    IdSimpleLogIn = IdSimpleGamesTab + 2, // Preserve existing command IDs.
    IdSimpleOpenVpx,
    IdSimpleSecondScreen,
    IdSimpleEditorLaunch,
    IdSimpleTableSetup,
    IdSimplePaletteBlue,
    IdSimplePaletteRose,
    IdSimpleDisplayScaling,
    IdSimpleDisplayOrientation,
    IdSimpleRefreshGame,
    IdOpenLibrary,
    IdLibrarySetup,
    IdInstallPluginZip,
};

inline constexpr int kPaletteChoiceIds[] = {IdSimplePalettePurple, IdSimplePaletteGold,
    IdSimplePaletteTeal, IdSimplePaletteBlue, IdSimplePaletteRose};
inline const wchar_t *paletteNameForControl(int id) {
    switch (id) {
        case IdSimplePalettePurple: return L"purple";
        case IdSimplePaletteGold: return L"gold";
        case IdSimplePaletteTeal: return L"teal";
        case IdSimplePaletteBlue: return L"blue";
        case IdSimplePaletteRose: return L"rose";
        default: return nullptr;
    }
}

enum class LaunchpadPage {
    Games,
    Insider,
};

enum class UpdateUiState {
    NotConfigured,
    Idle,
    Checking,
    Available,
    Downloading,
    ReadyToRestart,
    Installing,
    UpToDate,
    Failed,
};

inline constexpr int kMaintainOpenFolder = 6401;
inline constexpr int kMaintainChooseTable = 6402;
inline constexpr int kMaintainChooseRom = 6403;
inline constexpr int kMaintainExtract = 6404;
inline constexpr int kMaintainRepair = 6405;
inline constexpr int kMaintainDebug = 6406;
inline constexpr int kMaintainRemove = 6407;
inline constexpr int kMaintainConfigureVpx = 6408;
inline constexpr int kMaintainRename = 6409;
inline constexpr int kMaintainFavorite = 6410;
inline constexpr int kMaintainChooseArtwork = 6411;
inline constexpr int kMaintainRemoveArtwork = 6412;
inline constexpr int kMaintainRuntimeOptions = 6413;
inline constexpr int kMaintainOpenManual = 6414;
inline constexpr int kMaintainBackglass = 6415;
inline constexpr int kMaintainDriveTables = 6416;
inline constexpr int kMaintainBugs = 6448;
inline constexpr int kMaintainTopper = 6417;
/* The per-game topper choice, mirrored in Game startup settings. */
inline constexpr int kMaintainTopperAuto = 6418;
inline constexpr int kMaintainTopperKiki = 6419;
inline constexpr int kMaintainTopperDownloaded = 6420;
inline constexpr int kMaintainTopperOff = 6421;
inline constexpr int kMaintainTableType = 6422;
inline constexpr int kMaintainFindArtwork = 6423;
inline constexpr int kMaintainAutomaticTable = 6424;
inline constexpr int kMaintainTableAuthoring = 6425;
inline constexpr int kMaintainSpike2Serialized = 6428;
inline constexpr int kMaintainVideoGstreamer = 6442;
inline constexpr int kMaintainVideoDirect = 6443;
inline constexpr int kMaintainRadiumScenes = 6429;
inline constexpr int kMaintainGameUpdates = 6430;
inline constexpr int kToggleUpdateNotifications = 6431;
inline constexpr int kToggleTableUpdateNotifications = 6432;
inline constexpr int kMaintainMoveStorage = 6445;
inline constexpr int kTroubleStorageDefaults = 6523;
inline constexpr int kTroubleChangeVpx = 6502;
inline constexpr int kTroubleChangeTables = 6503;
inline constexpr int kTroubleChangeRuntime = 6504;
inline constexpr int kTroubleRepairVpx = 6505;
inline constexpr int kTroubleChangeMinimize = 6506;
inline constexpr int kTroubleRuntimeOptions = 6507;
inline constexpr int kTroubleOpenData = 6508;
inline constexpr int kTroubleClearData = 6509;
inline constexpr int kTroubleRotateDisplay = 6510;
inline constexpr int kTroubleDisplayScaling = 6511;
inline constexpr int kTroubleDownloadAccounts = 6515;
inline constexpr int kTroubleOpenLog = 6516;
inline constexpr int kTroubleOpenVpxIni = 6520;
inline constexpr int kTroubleOptions = 6521;
inline constexpr int kTroubleKeybindings = 6522;
inline constexpr int kConvertLegacyLibrary = 6524;
inline constexpr int kSystemPackages = 6525;
inline constexpr UINT_PTR kInputPollTimer = 9701;
inline constexpr int kTroubleTableCompanions = 6518;

}  // namespace kiki::gadget_app
