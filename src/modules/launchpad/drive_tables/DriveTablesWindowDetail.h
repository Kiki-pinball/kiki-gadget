#pragma once

#include "DriveFolderListing.h"
#include "platform/windows/style/SemanticColors.h"
#include "DriveTablesWindow.h"
#include "modules/game_import/stern_download/SternDownloadPlan.h"
#include "modules/workspace/shell/ToolWindowChrome.h"
#include "modules/workspace/shell/ToolWindowPlacement.h"
#include "modules/workspace/shell/ToolWorkerPool.h"

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace kiki::native::drive_tables {

using tool_workers::CancelToken;
using tool_workers::WorkerPool;
using tool_workers::postResult;

inline constexpr wchar_t kWindowClassName[] = L"KikiDriveTablesWindow";
inline constexpr wchar_t kWindowTitle[] = L"Shared Drive tables";
inline constexpr wchar_t kPlacementScope[] = L"global";
inline constexpr wchar_t kPlacementKey[] = L"drive-tables";
inline constexpr tool_placement::Defaults kPlacementDefaults{
    860, 640, 720, 480, 12};
inline constexpr int kRowHeight = 92;
inline constexpr std::size_t kMaxSizeQueries = 3;
inline constexpr int kProgressBarHeight = 10;
/* The launchpad's amber status colour, for error notices. */
inline constexpr COLORREF kWarningColor = kiki::native::ui_style::color::warning;
/* A table's companions (a .directb2s can be tens of MB) get a generous
 * ceiling. */
inline constexpr std::uint64_t kCompanionByteLimit = 256ull * 1024 * 1024;

enum ControlId {
    IdPin = 7400,
    IdClose,
    IdGameLabel,
    IdFolder,
    IdFolderNote,
    IdList,
    IdStatus,
    IdNotice,
    IdRetry,
    IdPrimary,
    IdOpenBrowser,
    IdCloseButton,
};

inline constexpr std::array<int, 2> kHeaderControls{IdPin, IdClose};

/* Results handed from worker threads to the window through PostMessage.
 * Each carries everything the UI needs so the thread never touches the
 * window state. */
enum WorkerMessage : UINT {
    kListingReady = WM_APP + 0x340,
    kSizeReady,
    kDownloadProgress,
    kDownloadFinished,
    kQueryVisibleSizes,
};

/* A folder page, root or game folder; `folderId` says which. */
struct ListingResult {
    bool ok = false;
    std::wstring folderId;
    std::vector<DriveEntry> entries;
    std::wstring error;
};

struct SizeResult {
    bool backgroundQuery = false;
    std::wstring fileId;
    bool ok = false;
    std::uint64_t bytes = 0;
};

struct DownloadResult {
    bool ok = false;
    bool cancelled = false;
    std::wstring tableFileId;
    std::wstring installedPath;
    std::wstring error;
    /* Companions that could not be fetched after the table itself landed;
     * the table still counts as installed. */
    std::vector<std::wstring> missedCompanions;
};

/* One file to fetch: Drive's download URL and where it lands. */
struct Transfer {
    std::wstring destination;
    std::wstring name;
    std::wstring fileId;
};

/* What the list shows for a table: the offer plus what already sits in the
 * game folder under its name, measured when the rows were filled. */
struct Row {
    TableOffer offer;
    bool installed = false;          // the .vpx exists in tableDirectory
    bool current = false;            // and it is the game's current table
    std::uint64_t partialBytes = 0;  // size of <destination>.part, 0 when none
};

/* What the primary button does and says, decided from the selection. */
enum class PrimaryAction { None, Download, Resume, UseInstalled, Continue, Cancel };

struct PrimaryButton {
    PrimaryAction action = PrimaryAction::None;
    std::wstring label;
    bool enabled = false;
};

struct State {
    HINSTANCE instance = nullptr;
    HWND window = nullptr;
    HWND owner = nullptr;
    DriveTablesContext context;
    /* A retarget that arrived during a download; applied once it ends so
     * the download's callbacks still belong to the game it was for. */
    std::optional<DriveTablesContext> pendingContext;
    tool_chrome::ThemeBrushes brushes;
    bool pinPreferenceExplicit = false;
    HFONT titleFont = nullptr;
    HFONT smallFont = nullptr;

    /* The root listing: every game folder, with the one matched to the
     * game (or chosen by the user) selected. */
    bool rootLoading = false;
    bool rootLoaded = false;
    std::vector<DriveEntry> folders;
    int selectedFolder = -1;
    bool folderChosenByUser = false;

    /* The selected folder's tables. `loadingFolderId` names the fetch in
     * flight so a stale result for an earlier folder is ignored. */
    std::wstring loadingFolderId;
    std::vector<Row> rows;
    std::wstring placeholder;  // shown as the only row while rows is empty

    /* Sizes come from one HEAD per table, requested lazily as rows are
     * drawn and remembered by file id across row rebuilds. */
    std::map<std::wstring, std::uint64_t> knownSizes;
    bool sizeQueryPosted = false;
    std::set<std::wstring> sizesRequested;
    std::set<std::wstring> sizesFailed;

    WorkerPool workers;
    CancelToken downloadCancel;
    bool downloading = false;
    std::wstring downloadingName;
    std::wstring downloadingFileId;
    std::uint64_t downloadedBytes = 0;
    std::uint64_t downloadTotal = 0;
    stern_download::TransferRate transferRate;
    bool noticeWarning = false;

    ~State();

    /* View (DriveTablesView.cpp). */
    void createControls();
    void createFonts();
    void layout() const;
    RECT progressBarRect() const;
    void applyTheme();
    void togglePinned();
    void savePlacement() const;
    void setNotice(const std::wstring &text, bool warning);
    void setStatus(const std::wstring &text) const;
    void refreshGameLabel() const;
    void refreshFolderNote() const;
    void refreshDestination() const;
    void fillFolders();
    void refreshRows();
    void refreshSelectionPanel() const;
    void refreshActions() const;
    PrimaryButton primaryButton() const;
    void drawRow(const DRAWITEMSTRUCT *item);
    void paintBrowser(HDC device, const RECT &client) const;
    int selectedRow() const;
    const Row *selectedRowInfo() const;
    void selectRowById(const std::wstring &tableFileId);
    std::wstring destinationFor(const DriveEntry &file) const;

    /* Actions (DriveTablesActions.cpp). */
    void retarget(const DriveTablesContext &next);
    void applyContext(const DriveTablesContext &next);
    void loadRoot();
    void selectMatchedFolder();
    void loadFolder(int index);
    void listingReady(std::unique_ptr<ListingResult> result);
    void rootReady(ListingResult &result);
    void folderReady(ListingResult &result);
    void folderPicked();
    void retryListing();
    void queryVisibleSizes();
    void requestSize(const std::wstring &fileId);
    void sizeReady(std::unique_ptr<SizeResult> result);
    void runPrimaryAction();
    void startDownload(const Row &row);
    void cancelDownload();
    void downloadProgressed(std::uint64_t bytes);
    void downloadFinished(std::unique_ptr<DownloadResult> result);
    void handOverTable(const std::wstring &path);
    void openInBrowser();
};

LRESULT CALLBACK windowProcedure(HWND window, UINT message, WPARAM wParam,
                                 LPARAM lParam);

}  // namespace kiki::native::drive_tables
