#pragma once

#include "BackglassWindow.h"
#include "BackglassInstall.h"
#include "BackglassThumbnails.h"
#include "ForumSession.h"
#include "TransliteLibrary.h"
#include "TopperMedia.h"
#include "VpsDatabase.h"
#include "modules/launchpad/vps_feedback/VpsFeedback.h"
#include <optional>
#include "modules/workspace/shell/ProgressPopup.h"
#include "modules/workspace/shell/ToolWindowChrome.h"
#include "modules/workspace/shell/ToolWindowPlacement.h"
#include "modules/workspace/shell/ToolWorkerPool.h"

#include <array>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace kiki::native::backglass {

inline constexpr wchar_t kWindowClassName[] = L"KikiBackglassWindow";
inline constexpr wchar_t kPlacementScope[] = L"global";
inline constexpr wchar_t kPlacementKey[] = L"backglass";
inline constexpr tool_placement::Defaults kPlacementDefaults{
    840, 640, 720, 480, 12};
inline constexpr int kRowHeight = 96;
inline constexpr int kThumbnailWidth = 132;
/* Typing pauses this long before the spreadsheet is searched, so a fast
 * typist does not fold every entry once per keystroke. */
inline constexpr UINT_PTR kSearchTimer = 1;
inline constexpr UINT kSearchDebounceMs = 250;

enum ControlId {
    IdPin = 7100,
    IdClose,
    IdSearch,
    IdOpenSpreadsheet,
    IdRefreshSpreadsheet,
    IdInstalledStatus,
    /* Link on the installed-status row: reveals the installed file in
     * Explorer. Hidden while nothing is installed. */
    IdShowFile,
    IdCatalogNote,
    /* Topper mode's two-line explainer: toppers are new with VPX 10.8.1
     * and a bare search list would not say what any of this is for. */
    IdTopperGuide,
    IdOptions,
    /* Switches the list between the spreadsheet and Kiki's translites. */
    IdShowAllTranslites,
    IdRetryTranslites,
    IdFeedbackOpen,
    IdFeedbackRate,
    IdFeedbackComment,
    IdFeedbackChoice,
    IdFeedbackAll,
    IdDownload,
    IdOpenPage,
    IdInstallFile,
    IdRemove,
    /* Topper mode only: opens the per-game topper source configuration. */
    IdTopperSettings,
    IdAccount,
    IdSignOut,
    IdMessage,
    /* The sign-in panel, shown only when a download needs a session. */
    IdSignInTitle,
    IdNameLabel,
    IdName,
    IdPasswordLabel,
    IdPassword,
    IdSignInNote,
    IdSignIn,
    IdSignInCancel,
    IdCloseButton,
};

inline constexpr std::array<int, 2> kHeaderControls{IdPin, IdClose};
inline constexpr std::array<int, 8> kSignInPanelControls{
    IdSignInTitle, IdNameLabel, IdName, IdPasswordLabel, IdPassword,
    IdSignInNote, IdSignIn, IdSignInCancel};

/* Results handed from worker threads to the window through PostMessage.
 * Each carries everything the UI needs so the thread never touches the
 * window state. */
enum WorkerMessage : UINT {
    kDatabaseReady = WM_APP + 0x310,
    kThumbnailReady,
    kDownloadProgress,
    kDownloadFinished,
    kTopperConversionFinished,
    kSignInFinished,
    kTranslitesReady,
    kTransliteBuilt,
    kTopperDriveFetched,
    kPageDetailsReady,
};

/* What one fetch of a selected row's download page yielded: the one-line
 * summary to show, or empty when the page said nothing useful. */
struct PageDetails {
    std::wstring pageUrl;
    std::wstring detail;
};

/* The "_Backglass" or "_Topper" listing, as fetched. The entries are raw
 * Drive rows; the family matching happens on the UI thread where the game
 * is known. */
struct TransliteListing {
    bool ok = false;
    std::vector<DriveEntry> files;
    /* Set when the folder could not be listed at all, which signed out means
     * the public page did not answer. */
    std::wstring error;
    bool needsSignIn = false;
};

/* A translite downloaded and turned into a .directb2s, ready for the UI
 * thread to install. The document is built off the UI thread because the
 * decode and the base64 of a multi-megabyte image are not instant. */
struct TransliteBuild {
    bool ok = false;
    std::wstring catalogSource;
    std::wstring documentPath;  // a temporary file, installed then deleted
    std::wstring error;
    ~TransliteBuild() {
        if (!documentPath.empty()) DeleteFileW(documentPath.c_str());
    }
};

struct DatabaseResult {
    bool ok = false;
    Database database;
    LoadReport report;
    std::wstring error;
};

struct DownloadResult {
    bool ok = false;
    forum::DownloadPage choice;
    forum::DownloadFlow flow;
    std::wstring fileId;
    /* The URL that was fetched (the page, or a chosen asset), which keys
     * the downloaded-toppers library so it is never fetched twice. */
    std::wstring sourceUrl;
    std::wstring catalogSource; // stable row URL, including for multi-file packs
    std::wstring downloadedPath;
    std::wstring serverFileName;
    std::wstring error;
};

struct SignInResult {
    bool ok = false;
    forum::Session session{std::wstring()};
    std::wstring error;
};

/* Which slice of the Kiki library the list shows beside the spreadsheet
 * rows. ThisGame is the selected game's own family, and nothing at all
 * for a game Kiki cannot identify; Everything is the whole folder behind
 * the "Show all Kiki artwork" box; Search is the rows matching what the
 * user typed, so both halves of the list answer the same query. */
enum class LibraryView { ThisGame, Everything, Search };

using tool_workers::CancelToken;
using tool_workers::WorkerPool;
using tool_workers::postResult;

struct State {
    HINSTANCE instance = nullptr;
    HWND window = nullptr;
    HWND owner = nullptr;
    BackglassContext context;
    tool_chrome::ThemeBrushes brushes;
    bool pinPreferenceExplicit = false;
    HFONT titleFont = nullptr;
    HFONT smallFont = nullptr;
    HFONT linkFont = nullptr;  // underlined, for the spreadsheet link

    Database database;
    bool databaseLoaded = false;
    bool databaseLoading = false;
    std::wstring cacheNote;  // successful refresh or an explicit cache fallback
    std::vector<BackglassOption> options;
    /* The keywords the list currently shows; empty means the per-game
     * list. A seeded search is one the tool started itself because the
     * game has no entry, which the catalog note explains. */
    std::wstring searchKeywords;
    bool searchSeeded = false;
    /* Programmatic edits of the search box (retarget, seeding) must not
     * restart the typing debounce. */
    bool settingSearchText = false;
    std::wstring installedPath;
    topper_media::Inventory installedToppers;
    media_installation::Installed installedBackglass;

    forum::Session session{std::wstring()};
    bool signInVisible = false;
    std::vector<int> signInHiddenControls;
    bool signingIn = false;
    /* The option to download once a sign-in the download asked for
     * succeeds; empty when the panel was opened for its own sake. */
    std::wstring pendingDownloadFileId;
    std::optional<BackglassOption> feedbackSource, browserSource;
    bool feedbackOptIn = true;
    vps_feedback::Library feedbackLibrary;
    std::set<std::wstring> declinedFeedback;

    /* The kind's library folder ("_Backglass" or "_Topper"), listed once
     * per window and then filtered on the UI thread as the selection
     * changes. translitesKind names the folder the listing belongs to. */
    std::vector<DriveEntry> transliteFiles;
    std::vector<TransliteOption> translites;
    MediaKind translitesKind = MediaKind::Backglass;
    bool translitesLoaded = false;
    bool translitesLoading = false;
    bool translitesSignedIn = false;
    std::wstring transliteNote;
    /* The Kiki-topper offer runs at most once per targeted game; a
     * retarget resets it. */
    /* Shows every family rather than the selected game's, for art whose game
     * Kiki has no profile for and for deliberately borrowing another game's
     * glass. */
    bool showAllTranslites = false;

    ThumbnailPainter thumbnails;
    std::set<std::wstring> thumbnailsRequested;
    std::set<std::wstring> thumbnailsFinished;
    /* Selected-row page inspection, cached per page URL for the window's
     * lifetime. An empty cached line means the page said nothing useful; a
     * failed fetch is cached the same way so selection never spams errors. */
    std::map<std::wstring, std::wstring> pageDetails;
    std::set<std::wstring> pageDetailsRequested;
    WorkerPool workers;
    CancelToken downloadCancel;
    progress_popup::Window progress;
    bool downloading = false;
    bool convertingVideo = false;

    ~State();

    /* View (BackglassView.cpp). */
    void createControls();
    void createFonts();
    void layout() const;
    void applyTheme();
    void togglePinned();
    void savePlacement() const;
    void setMessage(const std::wstring &text) const;
    void refreshInstalledStatus();
    void refreshAccount();
    void refreshActions() const;
    void loadFeedback();
    void refreshFeedback() const;
    void feedbackAction(int id);
    void captureFeedback(const BackglassOption &source);
    void confirmBrowserSource();
    void saveFeedback(const std::wstring &installed, const std::wstring &row);
    void refreshCatalogNote() const;
    /* What the selected row implies for an install: which table it was
     * made for, and where to fetch it when the tool cannot. */
    void refreshSelectionMessage() const;
    void showSignInPanel(bool visible);
    void fillOptions(bool preserveSelection = false);
    void drawOptionRow(const DRAWITEMSTRUCT *item);
    void drawTransliteRow(const DRAWITEMSTRUCT *item);
    const TransliteOption *selectedTranslite() const;
    /* How many rows the list currently has, whichever source is showing. */
    std::size_t rowCount() const;
    void drawLinkButton(const DRAWITEMSTRUCT *item) const;
    const BackglassOption *selectedOption() const;
    const BackglassOption *optionWithFileId(const std::wstring &fileId) const;
    std::wstring headerTitle() const;
    std::wstring gameLabel() const;
    bool searchMode() const { return !searchKeywords.empty(); }

    /* Actions (BackglassActions.cpp). */
    void retarget(const BackglassContext &next);
    void loadDatabase();
    void databaseReady(std::unique_ptr<DatabaseResult> result);
    std::wstring searchText() const;
    void setSearchText(const std::wstring &text);
    void scheduleSearch();
    /* Rebuilds the list from the search box: the per-game list when it is
     * empty, a spreadsheet search otherwise. `seedWhenEmpty` lets an empty
     * per-game list fall back to a search for the title's core; only a
     * fresh target does that, so clearing the box by hand stays empty. */
    void refreshOptions(bool seedWhenEmpty);
    void openSpreadsheet() const;
    void openInBrowser(const std::wstring &url) const;
    void requestThumbnail(const std::wstring &url);
    /* Kiki translites (TransliteSource.cpp). */
    LibraryView libraryView() const;
    void loadTranslites();
    void refreshTransliteAccount();
    void requestTransliteThumbnail(const std::wstring &fileId);
    void translitesReady(std::unique_ptr<TransliteListing> result);
    void transliteBuilt(std::unique_ptr<TransliteBuild> result);
    void refreshTranslites();
    void explainEmptyTranslites();
    void installSelectedTranslite();
    void thumbnailReady(const std::wstring &url);
    void runSelectedAction();
    void downloadAndInstall();
    void startDownload(const BackglassOption &option, const std::wstring &selectedUrl = {},
                       forum::DownloadFlow flow = {});
    void downloadFinished(std::unique_ptr<DownloadResult> result);
    void installFromFile();
    void installSource(const std::wstring &sourcePath, bool deleteSourceAfter,
                       const media_installation::Source &source = {});
    void removeInstalledBackglass();
    /* Opens Explorer with the installed backglass or topper selected. */
    void showInstalledFileInExplorer() const;
    void openSelectedPage();
    void beginSignIn();
    void signInFinished(std::unique_ptr<SignInResult> result);
    void signOut();

    /* Selected-row download details (BackglassPageDetails.cpp): one lazy
     * fetch of the row's download page, summarised on the message line. */
    void requestSelectedPageDetails();
    void pageDetailsReady(std::unique_ptr<PageDetails> result);
};

LRESULT CALLBACK windowProcedure(HWND window, UINT message, WPARAM wParam,
                                 LPARAM lParam);

/* "FullDMD" reads better as "Full DMD"; other spreadsheet feature tags
 * pass through unchanged. */
std::wstring featureLabel(const std::wstring &feature);

}  // namespace kiki::native::backglass
