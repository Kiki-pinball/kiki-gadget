#pragma once

#include "GameDownloadWindow.h"
#include "modules/updates/download/Download.h"
#include "core/AsyncSnapshot.h"
#include "platform/windows/style/SemanticColors.h"
#include "modules/game_import/game_download/GameDownloadPlan.h"
#include "modules/game_import/game_download/SternManifest.h"
#include "modules/workspace/shell/ToolWindowChrome.h"
#include "modules/workspace/shell/ToolWindowPlacement.h"
#include "modules/workspace/shell/ToolWorkerPool.h"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include "modules/download_accounts/SharedLibraryAccess.h"
#include <string>
#include <vector>

namespace kiki::native::game_download_window {

using game_download::FreeSpace;
using game_download::GameDownloadChoice;
using game_download::LocalCopy;
using tool_workers::CancelToken;
using tool_workers::postResult;
using tool_workers::WorkerPool;

inline std::string downloadSystem(const GameDownloadOffer &image) {
    const auto *offer = game_download::systemOffer(image);
    if (offer) {
        return offer->system;
    }
    return std::string();
}

inline game_download::PlatformFilter updatePlatform(const std::wstring &gameId) {
    for (const auto &offer : game_download::systemOffers()) {
        if (_wcsicmp(gameId.c_str(), offer.image.gameId.c_str()) == 0) {
            return game_download::platformFor(offer.image.platform);
        }
    }
    return game_download::PlatformFilter::All;
}

inline constexpr wchar_t kWindowClassName[] = L"KikiGameDownloadWindow";
inline constexpr wchar_t kUseKikiDrive[] = L"Use Kiki's Google Drive (recommended)";
inline constexpr wchar_t kPlacementScope[] = L"global";
inline constexpr wchar_t kPlacementKey[] = L"stern-download";
inline constexpr tool_placement::Defaults kPlacementDefaults{900, 680, 760, 520, 12};
inline constexpr int kRowHeight = 96;
inline constexpr int kProgressBarHeight = 10;
inline constexpr COLORREF kWarningColor = kiki::native::ui_style::color::warning;

enum ControlId {
    IdPin = 7300,
    IdClose,
    IdSearch,
    IdEditionFilter,
    IdCatalogNote,
    IdUseKikiDrive,
    IdRefreshCatalog,
    IdList,
    IdStatus,
    IdDestination,
    IdNotice,
    IdPrimary,
    IdOpenFolder,
    IdCloseButton,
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
    rom_launch::ProfileInventory profiles;
    std::wstring error;
};

struct DownloadResult {
    bool ok = false;
    bool cancelled = false;
    std::shared_ptr<const GameDownloadOffer> image; // snapshot survives account and catalog changes
    std::wstring archive;                        // the verified ZIP on success
    bool fromKikiDrive = false;
    std::wstring accountName;
    std::shared_ptr<const VerifiedLocalDownload> verifiedCopy; // keep the file stable through handoff
    std::wstring error;
};

struct SternManifestResult {
    bool ok = false;
    std::vector<GameDownloadOffer> images;
    std::wstring error;
};

struct State {
    HINSTANCE instance = nullptr;
    HWND window = nullptr;
    HWND owner = nullptr;
    GameDownloadContext context;
    bool preferKikiDrive = true; // this window only; never saved in settings
    tool_chrome::ThemeBrushes brushes;
    bool pinPreferenceExplicit = false;
    HFONT titleFont = nullptr;
    HFONT smallFont = nullptr;

    // Catalog visibility is independent of the runtime probe.
    bool probing = false;
    bool choicesReady = false;
    std::wstring probedRuntimePath;
    rom_launch::ProfileInventory profiles;
    std::vector<GameDownloadChoice> choices;
    std::vector<GameDownloadOffer> sessionCatalog, releases;
    std::optional<GameDownloadOffer> previousImage;
    bool checkingStern = false;
    struct DownloadGrants {
        google_drive::GameFiles files;
        google_drive::Grants systems;
    };
    kiki::AsyncSnapshot<DownloadGrants> grantLookup;
    std::wstring downloadAccount;
    bool downloadSignedIn = false;
    google_drive::GameFiles allowedFiles;
    google_drive::Grants allowedSystems;
    bool allowsDownload(const GameDownloadOffer &image) const;
    void rebuildPlatforms();
    bool sternManifestLoaded = false;

    /* What the list shows after the filter, with each row's on-disk state
     * measured when the rows were filled. */
    std::vector<GameDownloadChoice> rows;
    std::vector<LocalCopy> rowCopies;
    std::wstring placeholder; // shown as the only row while rows is empty
    game_download::EditionFilter editionFilter = game_download::EditionFilter::All;
    game_download::PlatformFilter platformFilter = game_download::PlatformFilter::All;
    FreeSpace freeSpace;
    bool noticeWarning = false;

    WorkerPool workers;
    CancelToken downloadCancel;
    bool downloading = false;
    bool verifyingLocalCopy = false;
    std::wstring downloadingFileName;
    std::uint64_t downloadedBytes = 0;
    std::uint64_t downloadingTotalBytes = 0;
    game_download::TransferRate transferRate;

    ~State();

    /* View (GameDownloadView.cpp). */
    void createControls();
    void createFonts();
    void layout() const;
    RECT progressBarRect() const;
    void applyTheme();
    void togglePinned();
    void savePlacement() const;
    void setNotice(const game_download::RowNotice &notice);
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
    const GameDownloadChoice *selectedChoice() const;
    void selectImage(const GameDownloadOffer *image);

    /* Actions (GameDownloadActions.cpp). */
    void retarget(const GameDownloadContext &next);
    void planChoices();
    void checkDownloadGrants(bool force = false);
    void downloadGrantsArrived();
    void probeRuntimeProfiles();
    void choicesArrived(std::unique_ptr<ProbeResult> result);
    void checkSternManifest();
    void checkSelectedPublisher();
    void sternManifestArrived(std::unique_ptr<SternManifestResult> result);
    game_download::PrimaryInputs primaryInputs() const;
    void runPrimaryAction();
    void startDownload(const GameDownloadChoice &choice, bool localCopy = false);
    void cancelDownload();
    void downloadProgressed(std::uint64_t bytes);
    void downloadFinished(std::unique_ptr<DownloadResult> result);
    void handOverArchive(const GameDownloadOffer &image, const std::wstring &archive);
    void openDownloadsFolder();
    void setUseKikiDrive(bool useDrive);
    bool confirmSternImage(const GameDownloadChoice &choice);
};

LRESULT CALLBACK windowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam);

} // namespace kiki::native::game_download_window
