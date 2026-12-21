#pragma once

#include "BackglassWindow.h"
#include "TopperMedia.h"
#include "TransliteLibrary.h"
#include "modules/workspace/shell/ToolWindowTheme.h"

#include <memory>
#include <optional>
#include <string>
#include <vector>

/* The topper side of the Backglass tool: pure per-kind wording plus the
 * State branches that TopperSource.cpp implements. The wording lives here,
 * inline and HWND-free, so a test can assert every label and dialog filter
 * the two modes disagree on. */
namespace kiki::native::backglass {

struct State;
struct BackglassOption;

/* "backglass"/"backglasses", "topper"/"toppers" or "ROM"/"ROMs", for
 * status lines. */
inline const wchar_t *mediaNoun(MediaKind kind, bool plural) {
    if (kind == MediaKind::Topper) return plural ? L"toppers" : L"topper";
    if (kind == MediaKind::Rom) return plural ? L"ROMs" : L"ROM";
    return plural ? L"backglasses" : L"backglass";
}

inline std::wstring mediaHeaderTitle(MediaKind kind, const std::wstring &game) {
    return (kind == MediaKind::Topper ? L"Topper · "
            : kind == MediaKind::Rom ? L"ROM · " : L"Backglass · ") + game;
}

/* The primary button's label: the kind's own remove/replace wording, and
 * the shared "Download and install" for a fresh install. */
inline const wchar_t *mediaActionLabel(media_installation::Action action, MediaKind kind) {
    if (kind != MediaKind::Rom)
        return media_installation::actionLabel(action, kind == MediaKind::Topper);
    switch (action) {
        case media_installation::Action::Remove: return L"Remove ROM";
        case media_installation::Action::Replace: return L"Replace ROM";
        case media_installation::Action::Install: break;
    }
    return media_installation::actionLabel(action, false);
}

/* The file name an install will produce beside the table, for messages
 * that tell the user what to expect before they click. */
inline std::wstring installTargetName(MediaKind kind, const std::wstring &stem) {
    return stem + (kind == MediaKind::Topper ? L".topper.mp4" : L".directb2s");
}

/* GetOpenFileNameW filter pairs; the arrays keep their embedded and double
 * trailing NULs. */
inline constexpr wchar_t kBackglassFileFilter[] =
    L"Backglass files (*.directb2s;*.zip;*.rar;*.7z)\0"
    L"*.directb2s;*.zip;*.rar;*.7z\0All files\0*.*\0";
inline constexpr wchar_t kTopperFileFilter[] =
    L"Topper videos (*.mp4;*.m4v;*.mov;*.avi;*.wmv;*.mkv;*.webm)\0"
    L"*.mp4;*.m4v;*.mov;*.avi;*.wmv;*.mkv;*.webm\0All files\0*.*\0";
/* A PinMAME set is one ZIP, possibly inside a bundle ZIP. */
inline constexpr wchar_t kRomFileFilter[] =
    L"ROM ZIP files (*.zip)\0*.zip\0All files\0*.*\0";

inline const wchar_t *installFileDialogFilter(MediaKind kind) {
    return kind == MediaKind::Topper ? kTopperFileFilter
         : kind == MediaKind::Rom ? kRomFileFilter : kBackglassFileFilter;
}

inline const wchar_t *installFileDialogTitle(MediaKind kind) {
    return kind == MediaKind::Topper
        ? L"Select a topper video to install for this table"
        : kind == MediaKind::Rom
        ? L"Select the PinMAME ROM ZIP to install for this table"
        : L"Select a backglass to install for this table";
}

inline const wchar_t *removeButtonLabel(MediaKind kind) {
    /* The topper button toggles the per-game choice (files stay); the
     * backglass and ROM ones still delete the installed file. */
    return kind == MediaKind::Topper ? L"Topper: Off"
         : kind == MediaKind::Rom ? L"Remove ROM"
                                  : L"Remove backglass";
}

/* The toggle reads as state — the same words as the launchpad button — and
 * clicking flips it. "Installed" would mislead: files stay put when the
 * topper is off. */
inline const wchar_t *topperToggleLabel(bool on) {
    return on ? L"Topper: On" : L"Topper: Off";
}

/* Green when the next launch shows a topper, red when it will not. */
inline tool_theme::ButtonColors topperToggleColors(bool on, bool pressed) {
    return on ? tool_theme::addButton(pressed)
              : tool_theme::removeButton(pressed);
}

/* The status line when nothing sits beside the table but the game's
 * built-in Kiki topper is what shows: the plain empty-state wording would
 * read as unfinished setup next to a green "Topper: On". */
inline std::wstring kikiTopperAllSetStatus(const std::wstring &game) {
    return (game.empty() ? L"This game" : game) +
           L"'s Kiki topper is on — nothing else to install.";
}

inline const wchar_t *downloadProgressTitle(MediaKind kind) {
    return kind == MediaKind::Topper ? L"Downloading topper"
         : kind == MediaKind::Rom ? L"Downloading ROM"
         : L"Downloading backglass";
}

inline const wchar_t *downloadFailedTitle(MediaKind kind) {
    return kind == MediaKind::Topper ? L"Topper download failed"
         : kind == MediaKind::Rom ? L"ROM download failed"
         : L"Backglass download failed";
}

/* A Kiki "_Topper" library row fetched to a temporary file by a worker,
 * ready for the UI thread to install: a video goes through the download
 * sniff and installTopperVideo, an image through installTopperImage with
 * the companion INI text that may have travelled with it
 * (TopperDriveSource.cpp). */
struct TopperDriveFetch {
    bool ok = false;
    std::wstring mediaPath;   // temporary; consumed or deleted by the dtor
    std::wstring fileName;    // the library name, decides video vs image
    std::wstring catalogSource; // stable Drive file identity
    std::string companionIni; // "<family>__<variant>.ini" text, may be empty
    std::wstring error;
    ~TopperDriveFetch() {
        if (!mediaPath.empty()) DeleteFileW(mediaPath.c_str());
    }
};

/* Holds `downloading` while installation prompts pump window messages, so
 * the table stays fixed until the whole transaction has ended, exactly as
 * installSource does. */
struct InstallationGuard {
    State &state;
    bool previous;
    explicit InstallationGuard(State &value);
    ~InstallationGuard();
};

/* State branches (TopperSource.cpp), reached from the shared window at its
 * dispatch points; each mirrors its backglass counterpart. */
bool topperMode(const State &state);
inline bool hasKikiMediaLibrary(MediaKind kind) {
    return kind == MediaKind::Backglass || kind == MediaKind::Topper;
}
/* Applies the context's kind to the shared chrome: renames the Remove
 * button and points the Kiki Drive library at the kind's folder
 * ("_Backglass" or "_Topper"), refetching when the kind changed. Safe to
 * call again on retarget. */
void applyMediaKind(State &state);
/* The per-game list and the keyword search for whichever kind is showing. */
std::vector<BackglassOption> mediaOptionsForGame(const State &state,
                                                 const std::wstring &title);
std::vector<BackglassOption> mediaSearchOptions(const State &state,
                                                const std::wstring &keywords);
void refreshTopperInstalledStatus(State &state);
topper_media::Kind topperKind(const TransliteOption &option);
topper_media::Action mediaAction(const State &state, const TransliteOption &option);
topper_media::Action mediaAction(const State &state, const BackglassOption &option);
bool removeTopperWithConfirmation(HWND owner, const std::wstring &table,
                                  topper_media::Kind kind, const std::wstring &label);
/* The game's edition-matched library image, from the raw Drive listing
 * so it is found whatever slice of the library the list is showing. */
std::optional<TransliteOption> kikiTopperLibraryImage(const State &state);
void useKikiTopper(State &state);
/* Installs one Drive library row (TopperDriveSource.cpp); the Download
 * button routes the selected row through this. */
void installTopperLibraryOption(State &state, const TransliteOption &row);
/* 1-based default row for the multi-file download chooser: the asset name
 * matching the most game-title words, so a many-game pack page preselects
 * this game's file. First row when nothing matches. */
int defaultDownloadChoice(const std::vector<std::wstring> &assetNames,
                          const std::wstring &gameTitle);
/* Installs a video beside the table; a non-empty `sourceUrl` is recorded
 * in Gadget's media catalog so re-picking the same download later skips the network,
 * and an empty one clears a stale record. */
void installTopperSourceFile(State &state, const std::wstring &sourcePath,
                             bool deleteSourceAfter,
                             const std::wstring &sourceUrl = {},
                             const std::wstring &catalogSource = {});
void installFetchedTopperImage(State &state, const std::wstring &sourcePath,
                               const std::string &companionIni,
                               const media_installation::Source &origin);
void removeInstalledTopper(State &state);

/* Per-game topper management (TopperManagerSource.cpp): a row this table
 * downloaded before is switched on without any network, and "Manage
 * toppers" shows the files beside the table with the Kiki toppers
 * standing out. */
bool reuseDownloadedTopper(State &state, const BackglassOption &option,
                           const std::wstring &selectedUrl);
void finishTopperDownload(State &state, const std::wstring &downloadedPath,
                          const std::wstring &serverFileName,
                          const std::wstring &sourceUrl,
                          const std::wstring &catalogSource = {});
void openTopperManager(State &state);
bool kikiTopperActiveNow(const State &state);
void toggleKikiTopper(State &state);

/* The Kiki "_Topper" library flow (TopperDriveSource.cpp): fetches the
 * selected row (and its companion INI) off the UI thread, then installs a
 * video through the topper video path and an image through
 * installTopperImage. */
void installSelectedTopperFromDrive(State &state);
void topperDriveFetched(State &state,
                        std::unique_ptr<TopperDriveFetch> result);

}  // namespace kiki::native::backglass
