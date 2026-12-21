#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "TopperSource.h"

#include "BackglassWindowDetail.h"
#include "KikiDriveFetch.h"
#include "TopperInstall.h"
#include "TopperMedia.h"
#include "TopperLibrary.h"
#include "platform/windows/dialogs/Notice.h"

#include <filesystem>
#include <fstream>
#include <utility>

/* The Kiki "_Topper" library flow: the Backglass tool's Topper mode lists
 * the shared Drive's topper artwork through the same listing machinery as
 * the translites (TransliteSource.cpp); what differs is what a fetched row
 * becomes. A video goes through the topper download sniff and
 * installTopperVideo; an image is placed as `<stem>.topper-image.<ext>`
 * with the screen placement its companion INI may carry. */
namespace kiki::native::backglass {
namespace {

namespace fs = std::filesystem;

std::string readFileBytes(const std::wstring &path) {
    std::ifstream input(fs::path(path), std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(input), {});
}

}  // namespace

/* The image counterpart of installTopperSourceFile: replace prompt,
 * install, status line. The source is a temporary the caller deletes. */
void installFetchedTopperImage(State &state, const std::wstring &sourcePath,
                               const std::string &companionIni, const media_installation::Source &origin) {
    InstallationGuard guard(state);
    auto extension = fs::path(sourcePath).extension().wstring();
    if (!extension.empty()) extension.erase(0, 1);
    if (extension.empty()) extension = L"png";
    const auto existing = topper_media::replacementPath(state.context.tablePath,
        topper_media::Kind::Image, extension, state.context.folderNamedCompanions);
    if (!existing.empty()) {
        const std::wstring question =
            L"This table already has a topper image:\r\n\r\n" +
            displayPath(existing) + L"\r\n\r\n" +
            topper_media::scopeDescription(state.context.tablePath, state.context.folderNamedCompanions) +
            L" Other versions referencing the replaced file will also use the new media.\r\n\r\nReplace it?";
        if (notice::show(state.window, question.c_str(),
                         L"Replace topper image",
                         MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) {
            state.setMessage(L"Kept the existing topper image.");
            return;
        }
    }
    std::wstring installed, error;
    if (!installTopperImage(sourcePath, state.context.tablePath, companionIni,
                            &installed, &error, state.context.folderNamedCompanions, origin)) {
        state.setMessage(error);
        notice::show(state.window, error.c_str(),
                     L"Topper image was not installed", MB_OK | MB_ICONERROR);
        return;
    }
    state.saveFeedback(installed, origin.row);
    state.refreshInstalledStatus();
    const TopperCompanionSettings settings =
        topperCompanionSettings(companionIni);
    std::wstring summary = L"Installed " +
        fs::path(installed).filename().wstring() +
        L" and pointed the Kiki plugin's topper at it.";
    if (!settings.screenRect.empty() || !settings.screenRotation.empty())
        summary += L" Applied the library's screen placement.";
    state.setMessage(summary);
    if (!origin.download.empty() && state.context.onSwitchToDownloads)
        state.context.onSwitchToDownloads(true);
    else if (origin.row.compare(0, 6, L"drive:") == 0 &&
             state.context.onKikiTopperActivated) {
        state.context.onKikiTopperActivated();
        state.refreshInstalledStatus();
    }
    if (state.context.reportStatus) state.context.reportStatus(summary);
}

void installSelectedTopperFromDrive(State &state) {
    const TransliteOption *option = state.selectedTranslite();
    if (option) installTopperLibraryOption(state, *option);
}

void installTopperLibraryOption(State &state, const TransliteOption &row) {
    const TransliteOption *option = &row;
    if (state.downloading || state.signingIn) return;
    if (state.context.tablePath.empty()) {
        state.setMessage(L"Select a table first.");
        return;
    }
    /* The companion rides along with its image; the listing already knows
     * whether one exists. */
    const DriveEntry *companion =
        topperCompanionFor(state.transliteFiles, option->file.name);
    state.downloading = true;
    state.refreshActions();
    state.setMessage(L"Fetching " + option->file.name + L"...");

    HWND target = state.window;
    const std::wstring fileId = option->file.id;
    const std::wstring fileName = option->file.name;
    const std::wstring companionId = companion ? companion->id : L"";
    const std::uint64_t byteLimit = isTopperLibraryVideo(fileName)
        ? kDriveVideoByteLimit : kDriveArtworkByteLimit;
    state.downloadCancel = state.workers.run(
        [target, fileId, fileName, companionId, byteLimit](
            const CancelToken &cancel) {
        auto result = std::make_unique<TopperDriveFetch>();
        result->fileName = fileName;
        result->catalogSource = topper_media::driveRow(fileId);
        const std::wstring media =
            kikiDriveTempPath(fs::path(fileName).extension().wstring());
        std::uint64_t lastBucket = static_cast<std::uint64_t>(-1);
        const auto report = [target, cancel, &lastBucket](std::uint64_t bytes) {
            if (cancel->load()) return false;
            const std::uint64_t bucket = bytes / (512 * 1024);
            if (bucket != lastBucket) {
                lastBucket = bucket;
                postResult(target, kDownloadProgress, static_cast<WPARAM>(-1),
                    std::make_unique<std::wstring>(
                        std::to_wstring(bytes / 1024) + L" KB"));
            }
            return true;
        };
        std::wstring error;
        if (media.empty()) {
            result->error = L"Windows would not provide a temporary folder.";
        } else if (!fetchKikiDriveFile(fileId, media, byteLimit, &error,
                                       report)) {
            result->error = error;
            removeKikiDriveTemp(media);
        } else {
            result->mediaPath = media;
            result->ok = true;
            if (!companionId.empty()) {
                /* A missing companion is not worth failing the install
                 * over; the image still works with the plugin defaults. */
                const std::wstring settings = kikiDriveTempPath(L".ini");
                std::wstring ignored;
                if (!settings.empty() &&
                    fetchKikiDriveFile(companionId, settings,
                                       kDriveCompanionByteLimit, &ignored,
                                       report))
                    result->companionIni = readFileBytes(settings);
                removeKikiDriveTemp(settings);
            }
        }
        if (cancel->load()) { result->ok = false; result->error = L"Cancelled."; }
        // Cancellation must also finish the UI operation and dismiss its popup.
        postResult(target, kTopperDriveFetched, 0, std::move(result));
    });
    CancelToken cancel = state.downloadCancel;
    progress_popup::Window &progress = state.progress;
    progress.show(state.instance, state.window, L"Installing Kiki artwork",
                  state.context.launchpadPalette, [cancel, &progress]() {
                      cancel->store(true);
                      progress.disableCancel();
                  });
    progress.setIndeterminate(true);
    progress.setStatus(L"Fetching Kiki artwork", L"Contacting Google Drive...");
}

void topperDriveFetched(State &state,
                        std::unique_ptr<TopperDriveFetch> result) {
    const bool cancelled = state.downloadCancel && state.downloadCancel->load();
    state.downloading = false;
    state.downloadCancel.reset();
    state.progress.close();
    state.workers.reap();
    state.refreshActions();
    if (!result) return;
    if (cancelled) { state.setMessage(L"Cancelled."); return; }
    if (!result->ok) {
        state.setMessage(result->error.empty()
                             ? std::wstring(L"The topper could not be fetched.")
                             : result->error);
        return;
    }
    if (isTopperLibraryVideo(result->fileName)) {
        // The stable Drive identity follows the installed file into Gadget's catalog.
        const std::wstring media = std::exchange(result->mediaPath, {});
        finishTopperDownload(state, media, result->fileName, {}, result->catalogSource);
        return;
    }
    installFetchedTopperImage(state, result->mediaPath, result->companionIni, {{}, result->catalogSource});
}

}  // namespace kiki::native::backglass
