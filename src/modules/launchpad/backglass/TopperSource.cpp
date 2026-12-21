#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "TopperSource.h"

#include "BackglassWindowDetail.h"
#include "RomSource.h"
#include "TopperInstall.h"
#include "TopperVideoConversion.h"
#include "TopperMedia.h"
#include "TopperLibrary.h"
#include "platform/windows/dialogs/Notice.h"

#include <filesystem>

/* The topper source: the same tool window browsing the spreadsheet's
 * topperFiles instead of b2sFiles. Everything list- and download-shaped is
 * shared with the backglass; what differs is here, mirroring how
 * TransliteSource.cpp keeps its source out of the shared files. */
namespace kiki::native::backglass {

namespace fs = std::filesystem;

InstallationGuard::InstallationGuard(State &value)
    : state(value), previous(value.downloading) {
    state.downloading = true;
    state.refreshActions();
}

InstallationGuard::~InstallationGuard() {
    state.downloading = previous;
    state.refreshActions();
}

bool topperMode(const State &state) {
    return state.context.kind == MediaKind::Topper;
}

void applyMediaKind(State &state) {
    SetWindowTextW(GetDlgItem(state.window, IdRemove),
                   removeButtonLabel(state.context.kind));
    /* Topper mode's local files live in the managed downloads library;
     * backglass mode keeps the direct file install. */
    SetWindowTextW(GetDlgItem(state.window, IdInstallFile),
                   topperMode(state) ? L"Manage toppers..." : L"Install a downloaded file...");
    ShowWindow(GetDlgItem(state.window, IdTopperSettings),
               topperMode(state) && state.context.openTopperSettings ? SW_SHOW : SW_HIDE);
    HWND guide = GetDlgItem(state.window, IdTopperGuide);
    SetWindowTextW(guide, romMode(state)
        ? romGuideText(state.context.romName).c_str()
        : L"Choose artwork, LEDs or a video for the window above the backglass. "
          L"VPX 10.8.1 or later shows your selection on the next launch.");
    ShowWindow(guide, topperMode(state) || romMode(state) ? SW_SHOW : SW_HIDE);
    /* ROM mode has no Kiki Drive library, so the filter and retry controls
     * that ride the search row would only mislead. */
    for (int id : {IdShowAllTranslites, IdRetryTranslites})
        ShowWindow(GetDlgItem(state.window, id), !state.context.sharedAccess || !hasKikiMediaLibrary(state.context.kind) ? SW_HIDE : SW_SHOW);
    if (topperMode(state)) ShowWindow(GetDlgItem(state.window, IdShowAllTranslites), SW_HIDE);
    /* Both media kinds browse a Kiki Drive library ("_Backglass" or
     * "_Topper"); a listing fetched for another kind is the wrong folder. */
    if ((!state.context.sharedAccess || state.translitesKind != state.context.kind) &&
        (state.translitesLoaded || !state.transliteFiles.empty())) {
        state.translitesLoaded = false;
        state.transliteFiles.clear();
        state.translites.clear();
        state.transliteNote.clear();
    }
    if (state.context.sharedAccess && hasKikiMediaLibrary(state.context.kind) && !state.translitesLoaded && !state.translitesLoading)
        state.loadTranslites();
    state.refreshTranslites();
    state.fillOptions();
    state.layout();
}

std::vector<BackglassOption> mediaOptionsForGame(const State &state,
                                                 const std::wstring &title) {
    /* A ROM is listed by its exact set, never by the game's title. */
    if (romMode(state)) return romsFor(state.database, state.context.romName);
    return topperMode(state)
        ? toppersFor(state.database, title, state.context.edition,
                     state.context.year)
        : backglassesFor(state.database, title, state.context.edition,
                         state.context.year);
}

std::vector<BackglassOption> mediaSearchOptions(const State &state,
                                                const std::wstring &keywords) {
    if (romMode(state)) return searchRoms(state.database, keywords);
    return topperMode(state) ? searchToppers(state.database, keywords)
                             : searchBackglasses(state.database, keywords);
}

void refreshTopperInstalledStatus(State &state) {
    state.installedPath.clear();
    state.installedToppers = topper_media::inventory(state.context.tablePath);
    const auto &video = state.installedToppers.video.path;
    const auto &image = state.installedToppers.image.path;
    const bool hasVideo = !video.empty(), hasImage = !image.empty();
    state.installedPath = hasVideo ? video : image;
    std::wstring text;
    if (hasVideo && hasImage)
        text = L"Installed: " + fs::path(video).filename().wstring() +
               L" (video) · " + fs::path(image).filename().wstring() +
               L" (image)";
    else if (hasVideo)
        text = L"Installed video: " + displayPath(video);
    else if (hasImage)
        text = L"Installed image: " + displayPath(image);
    else if (state.context.activeTopperKind &&
             state.context.activeTopperKind() == L"kiki")
        text = kikiTopperAllSetStatus(state.context.gameDisplayName);
    else
        text = state.context.tablePath.empty()
            ? std::wstring(L"No table selected.")
            : std::wstring(L"No topper installed for this table.");
    tool_chrome::setTextIfChanged(
        GetDlgItem(state.window, IdInstalledStatus), text.c_str());
    ShowWindow(GetDlgItem(state.window, IdShowFile),
               state.installedPath.empty() ? SW_HIDE : SW_SHOW);
    state.fillOptions(true);
}

topper_media::Kind topperKind(const TransliteOption &option) {
    return isTopperLibraryVideo(option.file.name)
        ? topper_media::Kind::Video : topper_media::Kind::Image;
}

topper_media::Action mediaAction(const State &state, const TransliteOption &option) {
    if (!topperMode(state)) return media_installation::actionFor(state.installedBackglass,
        media_installation::driveRow(option.file.id), !state.installedBackglass.path.empty());
    return topper_media::actionFor(state.installedToppers, topperKind(option),
                                   topper_media::driveRow(option.file.id));
}

topper_media::Action mediaAction(const State &state, const BackglassOption &option) {
    /* A present set is removable from any row that names it; there is no
     * record of which page it came from, and a set is never replaced. */
    if (romMode(state))
        return !state.installedPath.empty() &&
               _wcsicmp(romSetName(option.version).c_str(), state.context.romName.c_str()) == 0
            ? media_installation::Action::Remove : media_installation::Action::Install;
    if (!topperMode(state)) return media_installation::actionFor(state.installedBackglass,
        option.pageUrl, !state.installedBackglass.path.empty());
    return topper_media::actionFor(state.installedToppers,
        topper_media::catalogKind(state.installedToppers, option.pageUrl), option.pageUrl);
}

bool removeTopperWithConfirmation(HWND owner, const std::wstring &table,
                                  topper_media::Kind kind, const std::wstring &label) {
    const auto question = topper_media::removalQuestion(table, label);
    if (notice::show(owner, question.c_str(), L"Remove topper",
                     MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
        return false;
    std::wstring error;
    if (!topper_media::remove(table, kind, &error)) {
        notice::show(owner, error.c_str(), L"Topper was not removed", MB_OK | MB_ICONERROR);
        return false;
    }
    return true;
}

// Both the button and double-click use the same action, before sign-in or downloads.
void State::runSelectedAction() {
    if (downloading || signingIn || context.tablePath.empty()) return;
    const auto *drive = selectedTranslite();
    if (drive && drive->kikiTopper) {
        toggleKikiTopper(*this);
        return;
    }
    const auto *forum = selectedOption();
    if (!drive && !forum) return;
    const auto shown = drive ? mediaAction(*this, *drive) : mediaAction(*this, *forum);
    refreshInstalledStatus();
    // Refresh can rebuild the rows; resolve the selection again before acting.
    drive = selectedTranslite(); forum = selectedOption();
    if (!drive && !forum) return;
    if (shown != (drive ? mediaAction(*this, *drive) : mediaAction(*this, *forum))) {
        setMessage(L"The installed media changed. Check the updated action and try again.");
        return;
    }
    if (!topperMode(*this) && shown == media_installation::Action::Remove) {
        removeInstalledBackglass();
        return;
    }
    if (topperMode(*this)) {
        const auto kind = drive ? topperKind(*drive)
            : topper_media::catalogKind(installedToppers, forum->pageUrl);
        if (shown == topper_media::Action::Remove) {
            InstallationGuard guard(*this);
            const auto name = fs::path(installedToppers.get(kind).path).filename().wstring();
            if (removeTopperWithConfirmation(window, context.tablePath, kind, name)) {
                refreshInstalledStatus();
                const auto message = L"Removed " + name + L" from this table's topper settings.";
                if (context.reportStatus) context.reportStatus(message);
                setMessage(message);
            }
            return;
        }
    }
    if (selectedTranslite()) installSelectedTranslite();
    else downloadAndInstall();
}

void installTopperSourceFile(State &state, const std::wstring &sourcePath,
                             bool deleteSourceAfter,
                             const std::wstring &sourceUrl,
                             const std::wstring &catalogSource) {
    InstallationGuard guard(state);
    if (isTopperLibraryImage(sourcePath)) {
        installFetchedTopperImage(state, sourcePath, {}, {sourceUrl, catalogSource});
        if (deleteSourceAfter) DeleteFileW(sourcePath.c_str());
        return;
    }
    auto extension = fs::path(sourcePath).extension().wstring();
    if (!extension.empty()) extension.erase(0, 1);
    if (extension.empty()) extension = L"mp4";
    std::wstring incompatibility;
    const bool compatible = validateTopperMp4(sourcePath, &incompatibility);
    if (!compatible) extension = L"mp4";
    const auto existing = topper_media::replacementPath(state.context.tablePath,
        topper_media::Kind::Video, extension, state.context.folderNamedCompanions);
    if (!existing.empty()) {
        const std::wstring question =
            L"This table already has a topper video:\r\n\r\n" +
            displayPath(existing) + L"\r\n\r\n" +
            topper_media::scopeDescription(state.context.tablePath, state.context.folderNamedCompanions) +
            L" Other versions referencing the replaced file will also use the new media.\r\n\r\nReplace it?";
        if (notice::show(state.window, question.c_str(), L"Replace topper video",
                         MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) {
            if (deleteSourceAfter) DeleteFileW(sourcePath.c_str());
            state.setMessage(L"Kept the existing topper video.");
            return;
        }
    }
    if (!compatible) {
        // Transfer the busy state to the worker until its completion message.
        if (offerTopperConversion(state, sourcePath, deleteSourceAfter,
                                  {sourceUrl, catalogSource}, incompatibility)) guard.previous = true;
        return;
    }
    installPreparedTopper(state, sourcePath, deleteSourceAfter, {sourceUrl, catalogSource});
}

void installPreparedTopper(State &state, const std::wstring &sourcePath, bool deleteSourceAfter,
                           const media_installation::Source &origin) {
    std::wstring installed, error;
    if (!installTopperVideo(sourcePath, state.context.tablePath, &installed,
                            &error, state.context.folderNamedCompanions, origin)) {
        if (deleteSourceAfter) DeleteFileW(sourcePath.c_str());
        state.setMessage(error);
        notice::show(state.window, error.c_str(),
                     L"Topper video was not installed", MB_OK | MB_ICONERROR);
        return;
    }
    if (deleteSourceAfter) DeleteFileW(sourcePath.c_str());
    state.saveFeedback(installed, origin.row);
    state.refreshInstalledStatus();
    const std::wstring summary = L"Installed " +
        fs::path(installed).filename().wstring() +
        L" and pointed the Kiki plugin's topper at it.";
    state.setMessage(summary);
    /* A fresh download must actually show: an explicit Kiki choice would
     * otherwise outrank it invisibly. */
    if (state.context.onSwitchToDownloads) state.context.onSwitchToDownloads(false);
    if (state.context.reportStatus) state.context.reportStatus(summary);
}

/* The toggle behind the window's on/off button. Off disconnects, never
 * deletes: the installed video, image and their sidecar settings all stay,
 * so switching back is one click instead of a re-download. On releases the
 * choice back to automatic. */
void removeInstalledTopper(State &state) {
    if (state.downloading || state.signingIn) return;
    const bool on =
        state.context.topperOnNow ? state.context.topperOnNow()
                                  : state.context.topperOn;
    if (on) {
        if (!state.context.onTopperOff) return;
        state.context.onTopperOff();
        state.setMessage(
            L"Topper is off for " +
            (state.context.gameDisplayName.empty()
                 ? L"this table" : state.context.gameDisplayName) +
            L". Installed files were kept.");
    } else {
        if (!state.context.onTopperOn) return;
        state.context.onTopperOn();
    }
    state.refreshInstalledStatus();
    state.refreshActions();
}

}  // namespace kiki::native::backglass
