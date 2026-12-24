#pragma once

#include "KikiGadgetConstants.h"
#include "vps/VpsPlays.h"
#include "platform/windows/style/Surface2D.h"
#include "modules/runtime/sessions/TableLaunchPreparation.h"
#include "PathPicker.h"
#include "../platform/windows/InputMonitor.h"
#include "StartupLoad.h"
#include "modules/game_library/workbench/LibraryRefresh.h"
#include "modules/game_library/workbench/TableFolderSync.h"
#include "SelectedGamePreparation.h"
#include "GamePreparationStatus.h"
#include "SetupReadiness.h"
#include "TableIntegration.h"
#include "PinMameRomFlow.h"
#include "../core/AsyncSnapshot.h"
#include "TableActions.h"
#include "modules/launchpad/drive_tables/DriveFolderListing.h"
#include "modules/workspace/tooling/FirmwareArtworkProvider.h"

#include "../modules/diagnostics/ic_player/ScannerPort.h"
#include "../modules/launchpad/notifications/NotificationToasts.h"
#include "../modules/workspace/shell/ProgressPopup.h"
#include "../modules/runtime/sessions/RomLoadingState.h"
#include "../modules/workspace/shell/ToolWindowTheme.h"

#include <set>
#include "modules/updates/availability/UpdateAvailability.h"

namespace kiki::gadget_app {

namespace fs = std::filesystem;

using kiki::native::LaunchSettings;
using kiki::native::PortablePaths;
using kiki::native::RuntimeHost;
using kiki::native::RuntimeProbe;
using kiki::native::SessionLog;
using CommandLine = kiki::native::cli::Options;
using UpdateScope = kiki::native::cli::UpdateScope;

struct UpdateCheckSummary {
    std::wstring releaseVersion;
    std::wstring description;
    std::wstring failureDetail;
    bool downgradeRefused = false;
    size_t changedComponents = 0;
    std::wstring preparedHelper;
    std::wstring preparedJournal;
    UpdateScope scope = UpdateScope::All;
};

struct UpdateWorkResult {
    bool apply = false;
    int code = 0;
    UpdateCheckSummary summary;
    std::wstring checklistSummary;
    bool checklistWarning = false;
};

using UpdateProgressCallback = std::function<void(
    const kiki::native::update_progress::State &)>;

struct PageControl {
    HWND window = nullptr;
};

struct VpxSetupContext {
    PortablePaths paths;
    std::wstring executable;
    SessionLog *log = nullptr;
    HWND window = nullptr;
    /* The runtime Gadget found before this install; kept as LED Replay's
     * previous runtime right before the package replaces it. */
    std::wstring installedRuntime;
};

struct VpxSetupResult {
    std::wstring installedPackageSha256;
    std::wstring requiredGadgetVersion;
    std::vector<std::wstring> deferredCleanup;
    bool ok = false;
    bool offerRepair = false;
    bool offerUpdateCheck = false;  // only a newer Gadget brings matching support
    std::vector<std::wstring> changedFiles;
    std::wstring installedVpxExecutable;
    std::wstring error;
    std::wstring successMessage;
    bool probeAfterRestart = false;
};

struct PendingCard;
struct ExtractionWorkResult {
    bool supportUnavailable = false;
    std::shared_ptr<PendingCard> pendingCard;
    bool systemGame = false;
    bool conversion = false;
    std::wstring originalRoot;
    bool ok = false;
    bool cancelled = false;
    std::wstring destination;
    std::wstring error;
};

struct TableScriptResult {
    std::wstring table, romRoot, profile, error, tableDirectory;
    bool romSupported = false;
    std::wstring scriptProfile, scriptPath;
};

/* What an archive import already knows about its source, so the naming step
 * can offer the catalog's title and landing leaf instead of deriving them
 * from the file name. Empty fields fall back to the file-name derivation. */
struct ArchiveImportHints {
    std::wstring displayName;
    std::wstring landingLeaf;
};

struct ArtworkWorkResult {
    bool venom = false;
    bool ok = false;
    unsigned percent = 0;
    std::wstring message;
    bool insider = false;
    unsigned saved = 0;
};

// Owned by the library worker until StartupLoad publishes it. No UI
// objects or live application settings are accessed while scanning.
struct InstalledRom {
    std::wstring profile, directory, root;
};

struct LibraryProfiles {
    std::vector<InstalledRom> installations;
    std::wstring path;
    std::shared_ptr<const kiki::native::MachineProfiles> catalog;
    std::shared_ptr<const kiki::native::playfield_bundles::GamePaths> playfields;
    const kiki::native::MachineProfiles &forRuntime(const std::wstring &runtime) const {
        static const kiki::native::MachineProfiles unknown;
        return catalog && !path.empty() && path == runtime ? *catalog : unknown;
    }
};

struct StartupLibrary {
    LibraryProfiles profiles;
    bool achievementArtwork = false;
    kiki::native::workbench::Settings workbench;
    std::vector<kiki::native::TableEntry> tables;
    std::vector<kiki::launchpad::dashboard::PresentedItem> items;
    std::map<std::wstring, std::wstring> artwork;
    std::map<std::wstring, kiki::native::inspect::RootReport> roots;
    std::vector<kiki::native::game_readiness::State> readiness;
    std::wstring error;
};


struct VpxStatusResult {
    std::wstring executable, version;
    std::uint64_t revision = 0;
    kiki::native::vpxsetup::Readiness readiness;
};

struct AvailableUpdates {
    std::vector<kiki::native::update_availability::Offer> offers;
    std::vector<std::wstring> messages;
    unsigned checkedSources = 0;
    std::optional<bool> checklistAlert;
    bool sharedAccess = false;
};
struct TableUpdateResult {
    std::wstring directory, file;
    AvailableUpdates updates;
};
struct AppState {
    kiki::AsyncSnapshot<bool> sharedAccessCheck;
    kiki::AsyncSnapshot<bool> driveFolderCheck;
    native::drive_tables::SharedGameFolders driveFolders;
    kiki::AsyncSnapshot<AvailableUpdates> availableUpdateCheck;
    kiki::AsyncSnapshot<TableUpdateResult> tableUpdateCheck;
    std::unique_ptr<TableUpdateResult> lastTableUpdate;
    std::vector<kiki::native::update_availability::Offer> availableUpdates;
    ULONGLONG nextAvailableUpdateCheck = 0;
    std::optional<bool> checklistAlert;
    bool sharedAccess = false;
    bool checklistOpen = false;
    bool pendingPluginUpdateChecked = false;
    std::wstring vpxNextStepMessage;
    bool vpxInstallTableAction = false;
    /* "Launch in VPX" shows its runtime arrow (app/vpx/VpxRuntimeChoice). */
    bool vpxSplitVisible = false;
    ULONGLONG vpxActionPulseStarted = 0;
    std::wstring vpxActionPulsePending, vpxActionPulseGame;
    bool startupLoading = true, closeAfterStartup = false;
    bool startupAutoStart = false, libraryViewsInitialized = false;
    bool notificationsInitialized = false;
    std::wstring startupReplayLog;
    std::wstring startupLibraryError;
    std::vector<HWND> startupDisabledControls;
    std::thread tableScriptWorker;
    bool tableScriptRunning = false;
    /* Whether each artwork pack is installed, checked when first needed and
     * after an install. The check walks every file in a pack (about 1,600
     * stats), which is far too slow for paint and layout paths that only
     * need the answer. */
    struct ArtworkInstalled {
        bool achievements = false;
        bool dndTopper = false;
    } artworkInstalled;
    bool artworkBackground = false, closeAfterArtwork = false;
    bool dndTopperDownloadPending = false, downloadingDndTopper = false;
    bool dndTopperDeferred = false;
    std::thread artworkWorker;
    std::atomic<bool> artworkRunning{false}, artworkCancel{false};
    kiki::native::progress_popup::Window artworkProgress;
    std::function<void()> artworkContinuation;
    std::string badgeDownloadFamily;
    unsigned insiderArtworkRevision = 0;
    std::thread nodeLcdWorker;
    std::atomic<bool> nodeLcdRunning{false}, nodeLcdCancel{false};
    kiki::native::progress_popup::Window nodeLcdProgress;
    std::function<void()> nodeLcdContinuation;
    std::function<void()> nodeLcdInstalled;
    std::set<std::wstring> nodeLcdSkipped;
    std::wstring nodeLcdRequestKey;
    /* Saved forum sign-ins are touched after startup and every twelve hours
     * (ForumSessionRefresh.cpp); forumRefreshAt is the tick the last one started. */
    std::thread forumRefreshWorker;
    std::atomic<bool> forumRefreshRunning{false};
    ULONGLONG forumRefreshAt = 0;
    bool clearDataOnExit = false;
    ULONGLONG updateCleanupAt = 0;
    PortablePaths paths;
    LaunchSettings settings;
    SessionLog log;
    kiki::AsyncSnapshot<std::vector<std::wstring>> libraryPreparation;
    StartupLoad<StartupLibrary> startupLibraryLoad; // Joins before log is destroyed.
    kiki::AsyncSnapshot<VpxStatusResult> vpxStatusRefresh;
    kiki::AsyncSnapshot<StartupLibrary> libraryRefresh;
    kiki::AsyncSnapshot<native::workbench::TableFolderSyncResult> tableFolderSync;
    native::progress_popup::Window tableFolderSyncProgress;
    kiki::AsyncSnapshot<std::wstring> storageMove;
    native::progress_popup::Window storageProgress;
    std::wstring tableFolderSyncDirectory;
    kiki::native::workbench::LibraryRefreshSchedule libraryRefreshSchedule;
    kiki::AsyncSnapshot<std::vector<std::wstring>> gameTableRefresh;
    std::wstring gameTableRefreshDirectory;
    std::map<std::wstring, std::vector<std::wstring>> refreshedGameTables;
    std::wstring libraryRefreshSelection;
    std::function<void()> libraryRefreshContinuation;
    kiki::AsyncSnapshot<SelectedGamePreparationResult> selectedGamePreparation;
    GamePreparationStatus gamePreparationStatus;
    LaunchSettings selectedGameToolSettings;
    std::function<void()> selectedGamePreparationContinuation;
    /* Linked-table availability of the selected game. Inspection can run an
     * external tool, so it runs on a worker; readers use only the result
     * applied for the current request and fail closed while it is pending. */
    kiki::AsyncSnapshot<kiki::table_actions::Availability> tableAvailabilityCheck;
    std::wstring tableAvailabilityRequest, tableAvailabilityDirectory;
    kiki::table_actions::Availability tableAvailability;
    bool tableAvailabilityApplied = false;
    std::unique_ptr<RuntimeHost> runtime = std::make_unique<RuntimeHost>();
    struct RomStartResult {
        std::unique_ptr<RuntimeHost> runtime;
        LaunchSettings launch;
        std::wstring error;
        RuntimeProbe probe;
        bool systemModule = false;
    };
    kiki::AsyncSnapshot<RomStartResult> romStart;
    bool closeAfterRomStart = false;
    bool stopAfterRomStart = false;
    // Set while a system start can still be abandoned; the start polls it.
    std::shared_ptr<std::atomic<bool>> romStartAbort;
    RuntimeProbe probe;
    kiki::native::workbench::Settings workbench;
    kiki::native::setup_selections::Locations setupSelections;
    SetupReadiness setupState = SetupReadiness::Checking;
    bool openedLibrary = false;
    bool libraryAvailable() const { return canOpenLibrary(setupState, openedLibrary); }
    std::wstring setupDetail;
    bool setupReady() const { return setupState == SetupReadiness::Ready; }
    std::vector<kiki::native::inspect::RootReport> gameRoots;
    std::vector<kiki::native::DiscoveredGame> discoveredGames;
    std::vector<kiki::native::TableEntry> tables;
    kiki::AsyncSnapshot<TableIntegrationResults> tableIntegrationScan;
    std::map<std::wstring, TableIntegrationCheck> tableIntegrationCache;
    std::wstring tableIntegrationRequest;
    bool checkingNewerTable = false;
    std::pair<std::wstring, std::wstring> pendingCompanionTableChange;
    // Only explicit installs enqueue a layout choice. Library scans alone never prompt.
    std::vector<std::wstring> installedTablesAwaitingLayout;
    std::vector<kiki::launchpad::dashboard::PresentedItem> dashboardItems;
    std::map<std::wstring, std::wstring> inferredRootArtwork;
    bool inferredArtworkLoaded = false;  // the on-disk cache was read once
    /* Identity inspections of extracted roots, keyed by the normalised
     * lower-cased root path. Listing, readiness and profile lookups all ask
     * about the same handful of roots several times per refresh; each root
     * is read once and the map is emptied whenever a refresh starts or a
     * root is chosen, imported or renamed. See inspectRootForListing. */
    std::map<std::wstring, kiki::native::inspect::RootReport> inspectedRoots;
    LibraryProfiles libraryProfiles;
    std::vector<kiki::native::game_readiness::State> gameReadiness;
    // Whether the selected table has a .directb2s beside it; paints the
    // Backglass button.
    bool selectedBackglassInstalled = false;
    // Same for `<stem>.topper.*`; paints the Topper button.
    /* "Topper: On": the selected game will actually show a topper at the
     * next VPX launch (source chosen, VPX topper window enabled, and a
     * download or ready Kiki topper present). */
    bool selectedTopperOn = false;
    kiki::launchpad::dashboard::ArtworkCache dashboardArtwork;
    kiki::native::workspace::Windows workspaceWindows;
    kiki::native::achievements::View achievements;
    kiki::native::remote::Session remoteSession;
    kiki::native::managed_vpx::SidecarLease managedVpxLease;
    kiki::native::progress_popup::Window vpxLoadingProgress;
    kiki::native::rom_loading::State romLoading;
    struct VpxSaveSnapshotResult {
        bool verified = false;
        std::wstring id, error;
    };
    kiki::AsyncSnapshot<VpxSaveSnapshotResult> vpxSaveSnapshot;
    std::function<void()> afterVpxSaveSnapshot;
    bool closeAfterVpxSaveSnapshot = false;
    kiki::native::table_launch::Preparation vpxLaunchPreparation;
    std::function<void(const kiki::native::table_launch::Result &)> afterVpxLaunchPreparation;
    bool vpxLoading = false;
    bool vpxLoadingSlow = false;
    ULONGLONG vpxLoadingStarted = 0;
    std::wstring vpxLoadingTable;
    HANDLE managedVpxProcess = nullptr;
    // The launch record a preparation produced, until a VPX process takes it
    // over; then the record that process reads, until the process has ended.
    std::shared_ptr<kiki::native::table_launch::LaunchRecord> pendingLaunchRecord, managedVpxLaunchRecord;
    // Close once stopped game sessions have finished shutting down. The one
    // deadline for the whole close is set when a close is first accepted; past
    // it the watchdog ends the process. A shutdown that was not clean refuses
    // the next launch once.
    bool systemStopping = false, closeAfterSystemStop = false, teardownFailed = false, closeWatchdogFiring = false, closeAccepted = false;
    ULONGLONG closeDeadline = 0;
    vps_ui::Plays vpsPlays;
    HFONT font = nullptr;
    HFONT titleFont = nullptr;
    HFONT cardTitleFont = nullptr;
    HFONT smallFont = nullptr;
    HBRUSH backgroundBrush = nullptr;
    HBRUSH panelBrush = nullptr;
    HBRUSH editBrush = nullptr;
    HBRUSH simpleBrush = nullptr;
    HWND window = nullptr;
    native::ui_style::DcRenderer buttonRenderer;
    ID2D1Factory *d2dFactory = nullptr;
    IDWriteFactory *writeFactory = nullptr;
    ID2D1HwndRenderTarget *renderTarget = nullptr;
    Microsoft::WRL::ComPtr<ID2D1BitmapBrush> headerIcon;
    std::vector<PageControl> pageControls;
    std::wstring tappedSwitch;
    bool wasRunning = false, pendingAudioStatus = false;
    bool toolkitVisible = false;
    /* "2nd Screen: On": the launchpad's toggle mirrors the Second Screen
     * window, and appears only while a running ROM publishes that screen. */
    bool secondScreenAvailable = false;
    std::wstring secondScreenAction;
    bool secondScreenOn = false;
    std::thread vpxSetupWorker;
    std::atomic_bool vpxSetupRunning{false};
    // An Options repair reports to the panel instead of opening setup dialogs.
    bool vpxSetupInline = false;
    HWND vpxSetupStatusTarget = nullptr;
    bool guidedSetupActive = false;
    kiki::native::progress_popup::Window vpxSetupProgress;
    std::uint64_t selectedVpxRevision = 0;
    bool resumeAddGameAfterSetup = false;
    LaunchpadPage launchpadPage = LaunchpadPage::Games;
    UpdateUiState updateUiState = UpdateUiState::Idle;
    std::wstring updateReleaseVersion;
    std::wstring updateReleaseNotes;
    std::wstring updateDetail;
    std::wstring preparedUpdateHelper;
    std::wstring preparedUpdateJournal;
    UpdateScope updateScope = UpdateScope::All;
    std::thread updateWorker;
    std::atomic_bool updateWorkRunning{false};
    std::atomic_bool updateCancelRequested{false};
    kiki::native::progress_popup::Window updateProgress;
    std::thread extractionWorker;
    std::atomic_bool extractionRunning{false};
    std::atomic_bool extractionCancel{false};
    // Native package adapters also use this worker to unpack their files.
    bool extractionInstallsRomSet = false;
    std::vector<std::wstring> conversionQueue;
    kiki::native::progress_popup::Window extractionProgress;
    std::wstring pendingImportSource;
    std::wstring pendingImportDestination;
    std::wstring pendingImportKey;
    std::wstring pendingImportTableDirectory;
    std::wstring pendingImportDashboardName;
    bool pendingImportCreatesStandaloneLibraryItem = false;
    std::function<void()> pendingSystemGameInstalled;
    bool displayOnly = false;
    DWORD runForMilliseconds = 0;
    UINT dpi = 96;
    UINT pollTimerIntervalMilliseconds = 0;
    bool mainWindowIsInTray = false;
    /* The system-wide log-in hotkey as registered; re-registered when the
     * workbench setting changes. */
    kiki::native::bindings::InputMonitor inputMonitor;
    /* The serial login scanner, plus the setting it was opened from so a
     * changed port reopens. A reader that is unplugged or still in
     * keyboard mode is retried quietly and reported once. */
    kiki::native::ic::ScannerPort loginScanner;
    std::wstring registeredLoginScannerPort;
    unsigned registeredLoginScannerBaud = 0;
    bool loginScannerReported = false;
    ULONGLONG loginScannerRetryAt = 0;
    /* File-based IC actions target the selected library game. Keep that
     * independently of the last ROM-test LaunchSettings so choosing a card
     * can never redirect or overwrite a future standalone launch. */
    std::wstring selectedGameStatePath;
    std::wstring selectedGameProfileId;
    kiki::launchpad::notifications::NotificationToasts notifications;
};

using LaunchpadPalette = kiki::native::tool_theme::LaunchpadPalette;

struct AddGameSourceContext {
    AppState *state = nullptr;
    HFONT font = nullptr;
    int result = IDCANCEL;
};

}  // namespace kiki::gadget_app
