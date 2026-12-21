#pragma once

#include "SternDownloadWindow.h"
#include "modules/updates/download/Download.h"
#include "core/AsyncSnapshot.h"
#include "modules/launchpad/drive_tables/TableAvailability.h"
#include "platform/windows/style/SemanticColors.h"
#include "modules/game_import/stern_download/SternDownloadPlan.h"
#include "modules/game_import/stern_download/SternManifest.h"
#include "modules/workspace/shell/ToolWindowChrome.h"
#include "modules/workspace/shell/ToolWindowPlacement.h"
#include "modules/workspace/shell/ToolWorkerPool.h"

#include <array>
#include <cstdint>
#include <memory>
#include "modules/download_accounts/SharedLibraryAccess.h"
#include <string>
#include <vector>

namespace kiki::native::stern_download_window {

using stern_download::FreeSpace;
using stern_download::LocalCopy;
using stern_download::SternDownloadChoice;
using tool_workers::CancelToken;
using tool_workers::WorkerPool;
using tool_workers::postResult;

inline std::string downloadSystem(const stern::SdImage &image) {
    const auto *offer = stern_download::systemOffer(image);
    return offer ? offer->system : std::string();
}

inline stern_download::PlatformFilter updatePlatform(const std::wstring &gameId) {
    for (const auto &offer : stern_download::systemOffers())
        if (_wcsicmp(gameId.c_str(), offer.image.gameId.c_str()) == 0)
            return stern_download::platformFor(offer.image.platform);
    return stern_download::PlatformFilter::All;
}

inline constexpr wchar_t kWindowClassName[] = L"KikiSternDownloadWindow";
inline constexpr wchar_t kUseKikiDrive[] = L"Use Kiki's Google Drive (recommended)";
inline constexpr wchar_t kPlacementScope[] = L"global";
inline constexpr wchar_t kPlacementKey[] = L"stern-download";
inline constexpr tool_placement::Defaults kPlacementDefaults{
    900, 680, 760, 520, 12};
inline constexpr int kRowHeight = 96;
inline constexpr int kProgressBarHeight = 10;
/* The launchpad's amber status colour, for the warning notice and the
 * badges that say a version will not run. */
inline constexpr COLORREF kWarningColor = kiki::native::ui_style::color::warning;

enum ControlId {
    IdPin = 7300,
    IdClose,
    IdSearch,
    IdSupportFilter,
    IdEditionFilter,
    IdCatalogNote,
    IdUseKikiDrive,
    IdCheckStern,
    IdList,
    IdStatus,
    IdDestination,
    IdNotice,
    IdPrimary,
    IdOpenFolder,
    IdCloseButton,
    IdRefreshTables,
    IdPlatformFilter,
};

inline constexpr std::array<int, 2> kHeaderControls{IdPin, IdClose};

/* Results handed from worker threads to the window through PostMessage.
 * Each carries everything the UI needs so the thread never touches the
 * window state. */
enum WorkerMessage : UINT {
    kChoicesReady = WM_APP + 0x330,
    kSternManifestReady,
    kDownloadProgress,
    kDownloadFinished,
    kRomSetProgress,
};

struct ProbeResult {
    bool ok = false;
    std::vector<std::wstring> profileIds;
    std::wstring error;
};

struct DownloadResult {
    bool ok = false;
    bool cancelled = false;
    std::shared_ptr<const stern::SdImage> image;  // snapshot survives account and catalog changes
    std::wstring archive;                   // the verified ZIP on success
    bool fromKikiDrive = false;
    std::wstring accountName;
    std::shared_ptr<const VerifiedLocalDownload> verifiedCopy; // keep the file stable through handoff
    std::wstring error;
};

struct SternManifestResult {
    bool ok = false;
    std::vector<stern::SdImage> images;
    std::wstring error;
};

struct State {
    HINSTANCE instance = nullptr;
    HWND window = nullptr;
    HWND owner = nullptr;
    SternDownloadContext context;
    bool preferKikiDrive = true;  // this window only; never saved in settings
    tool_chrome::ThemeBrushes brushes;
    bool pinPreferenceExplicit = false;
    HFONT titleFont = nullptr;
    HFONT smallFont = nullptr;

    /* The runtime's profile inventory, read once on a worker. Until it
     * arrives the list shows a placeholder; if it fails, every row reads as
     * unsupported. */
    bool probing = false;
    bool choicesReady = false;
    std::wstring probedRuntimePath;
    std::vector<std::wstring> profileIds;
    std::vector<SternDownloadChoice> choices;
    std::vector<stern::SdImage> sessionCatalog;
    bool checkingStern = false;
    kiki::AsyncSnapshot<drive_tables::TableAvailability> tableLookup;
    drive_tables::TableAvailability tableInventory;
    std::wstring tableAccount;
    bool tableSignedIn = false;
    bool tableAccess = false;
    google_drive::GameFiles allowedFiles;
    google_drive::Grants allowedSystems;
    bool allowsDownload(const stern::SdImage &image) const;
    void rebuildPlatforms();
    struct TableProgress {
        std::mutex mutex;
        google_drive::GameFiles files;
        google_drive::Grants systems;
        bool grantsReady = false;
        drive_tables::TableAvailability inventory;
        bool changed = false;
    };
    std::shared_ptr<TableProgress> tableProgress;
    bool sternManifestLoaded = false;

    /* What the list shows after the filter, with each row's on-disk state
     * measured when the rows were filled. */
    std::vector<SternDownloadChoice> rows;
    std::vector<LocalCopy> rowCopies;
    std::wstring placeholder;  // shown as the only row while rows is empty
    stern_download::SupportFilter supportFilter = stern_download::SupportFilter::Supported;
    stern_download::EditionFilter editionFilter = stern_download::EditionFilter::All;
    stern_download::PlatformFilter platformFilter = stern_download::PlatformFilter::All;
    FreeSpace freeSpace;
    bool noticeWarning = false;

    WorkerPool workers;
    CancelToken downloadCancel;
    bool downloading = false;
    bool verifyingLocalCopy = false;
    std::wstring downloadingFileName;
    std::uint64_t downloadedBytes = 0;
    std::uint64_t downloadingTotalBytes = 0;
    stern_download::TransferRate transferRate;

    ~State();

    /* View (SternDownloadView.cpp). */
    void createControls();
    void createFonts();
    void layout() const;
    RECT progressBarRect() const;
    void applyTheme();
    void togglePinned();
    void savePlacement() const;
    void setNotice(const stern_download::RowNotice &notice);
    void setStatus(const std::wstring &text) const;
    void refreshCatalogNote() const;
    void refreshDestination();
    void refreshFilters() const;
    void refreshRows();
    void refreshSelection();
    void refreshActions() const;
    void drawRow(const DRAWITEMSTRUCT *item) const;
    void paintBrowser(HDC device, const RECT &client) const;
    std::wstring searchText() const;
    int selectedRow() const;
    const SternDownloadChoice *selectedChoice() const;
    void selectImage(const stern::SdImage *image);

    /* Actions (SternDownloadActions.cpp). */
    void retarget(const SternDownloadContext &next);
    void planChoices();
    void checkTableAvailability(bool force = false);
    void tableAvailabilityArrived();
    drive_tables::TableStatus tableStatus(const SternDownloadChoice &choice) const;
    void probeRuntimeProfiles();
    void choicesArrived(std::unique_ptr<ProbeResult> result);
    void checkSternManifest();
    void checkSelectedPublisher();
    void sternManifestArrived(std::unique_ptr<SternManifestResult> result);
    stern_download::PrimaryInputs primaryInputs() const;
    void runPrimaryAction();
    void startDownload(const SternDownloadChoice &choice, bool localCopy = false);
    void cancelDownload();
    void downloadProgressed(std::uint64_t bytes);
    void downloadFinished(std::unique_ptr<DownloadResult> result);
    void handOverArchive(const stern::SdImage &image,
                         const std::wstring &archive);
    void openDownloadsFolder();
    void setUseKikiDrive(bool useDrive);
    bool confirmSternImage(const SternDownloadChoice &choice);
};

LRESULT CALLBACK windowProcedure(HWND window, UINT message, WPARAM wParam,
                                 LPARAM lParam);

}  // namespace kiki::native::stern_download_window
