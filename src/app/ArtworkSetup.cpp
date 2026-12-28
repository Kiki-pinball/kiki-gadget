#include "KikiGadgetOperations.h"
#include "modules/launchpad/artwork/ArtworkDownload.h"
#include "modules/launchpad/backglass/TopperInstall.h"
#include "modules/launchpad/artwork/InsiderArtworkDownload.h"
#include <optional>
#include "../modules/game_library/paths/NearbyFolder.h"

namespace kiki::gadget_app {
void refreshArtworkInstalledState(AppState *state) {
    if (!state) return;
    using namespace kiki::native;
    state->artworkInstalled.dndTopper =
        artwork::hasCurrentRevision(state->paths.dataRoot, artwork::dnd_topper);
    state->artworkInstalled.achievements =
        artwork::hasCurrentRevision(state->paths.dataRoot, artwork::achievements);
}

namespace {
void startArtwork(AppState *state, kiki::native::artwork::Pack pack,
                  const std::wstring &title, const std::wstring &archive,
                  std::function<void()> continuation, bool background,
                  std::optional<kiki::native::insider_artwork::Request> direct = {},
                  HWND owner = nullptr,
                  std::optional<kiki::native::artwork::PublicTopper> photos = {}) {
    using namespace kiki::native;
    if (state->artworkRunning.load()) {
        appendStatus(state, L"An artwork download is already running. Try again when it finishes.");
        return;
    }
    state->artworkBackground = background;
    state->downloadingDndTopper = pack.id && std::wstring_view(pack.id) == artwork::dnd_topper.id;
    if (state->artworkWorker.joinable()) state->artworkWorker.join();
    state->artworkCancel.store(false);
    state->artworkRunning.store(true);
    state->artworkContinuation = std::move(continuation);
    if (!background && !state->artworkProgress.show(GetModuleHandleW(nullptr), owner ? owner : state->window,
        title, state->workbench.launchpadPalette, [state]() {
            state->artworkCancel.store(true);
            state->artworkProgress.disableCancel();
            state->artworkProgress.setStatus(L"Cancelling", L"Your saved progress is unchanged.");
        })) {
        state->artworkRunning.store(false);
        state->downloadingDndTopper = false;
        state->artworkContinuation = {};
        return;
    }
    const auto data = state->paths.dataRoot;
    state->artworkWorker = std::thread([state, pack, archive, direct, data, photos]() {
        auto result = std::make_unique<ArtworkWorkResult>();
        auto last = GetTickCount64();
        std::wstring phase;
        const auto progress = [&](const std::wstring &message, unsigned percent) {
            if (state->artworkCancel.load()) return false;
            const auto now = GetTickCount64();
            if (message != phase || now - last >= 200 || percent == 100) {
                auto update = std::make_unique<ArtworkWorkResult>();
                update->message = message;
                update->percent = percent;
                if (PostMessageW(state->window, kArtworkProgressMessage, 0, reinterpret_cast<LPARAM>(update.get()))) update.release();
                last = now; phase = message;
            }
            return true;
        };
        result->insider = direct.has_value();
        try {
            if (photos) {
                result->venom = *photos == artwork::PublicTopper::Venom;
                result->ok = artwork::prepareTopper(data, *photos, &result->message, progress);
            } else if (direct) {
                const auto outcome = insider_artwork::download(data, *direct, progress);
                result->ok = outcome.complete();
                result->saved = outcome.saved;
                result->message = outcome.message;
                if (result->ok && direct->kind == insider_artwork::Kind::Badges && !outcome.saved && outcome.cached)
                    result->message = L"All " + std::to_wstring(outcome.cached) + L" badges are already available offline.";
                else if (result->ok)
                    result->message = std::to_wstring(outcome.saved) + L" images downloaded. " +
                        std::to_wstring(outcome.cached) + L" already available offline.";
            } else {
                result->ok = archive.empty()
                    ? artwork::download(data, pack, &result->message, progress)
                    : artwork::install(data, pack, archive, &result->message, progress);
            }
        } catch (const std::exception &) {
            result->message = L"The artwork could not be installed. Your saved progress is unchanged.";
        }
        if (PostMessageW(state->window, kArtworkFinishedMessage, 0, reinterpret_cast<LPARAM>(result.get()))) result.release();
    });
}

}  // namespace

namespace {
// The only way to contact the public image store is an explicit selection here.
// Never include a player identifier, game session or cabinet credential.
int chooseInsiderArtwork(AppState *state, HWND owner, const std::wstring &title,
                         const kiki::native::insider_artwork::Request &request) {
    using namespace kiki::native;
    const auto files = insider_artwork::inspect(state->paths.dataRoot, request);
    const bool badges = request.kind == insider_artwork::Kind::Badges;
    const auto item = badges ? L" badges" : L" avatars";
    const std::wstring heading = files.complete() ? L"Already installed" :
        files.installed ? L"Some images are missing" : L"Get images for offline use";
    const std::wstring detail = std::to_wstring(files.installed) + L" of " +
        std::to_wstring(files.total) + item + L" available offline. "
        L"Only the download actions below contact Stern’s public image storage. No player data is sent.";
    std::vector<choice::Item> options;
    if (!files.complete() && files.total)
        options.push_back(choice::fileAction(1, ui_style::setup::Mark::Download,
            files.installed ? L"Download missing images" : L"Download from Stern", L"Keep existing images"));
    if (badges)
        options.push_back(choice::fileAction(2, ui_style::setup::Mark::Archive,
            L"Import local ZIP", L"Use a badge pack on this computer"));
    if (files.installed)
        options.push_back(choice::fileAction(3, ui_style::setup::Mark::Download,
            L"Download all again", L"Replace cached images with verified copies from Stern"));
    if (options.empty()) return 0;
    return choice::showConfirmation(owner, title, heading, detail, options,
        files.installed ? L"Keep current images" : L"Cancel", dialogTheme(state));
}
} // namespace

void requestSternBadges(AppState *state, const std::string &family, const std::wstring &title) {
    using namespace kiki::native;
    if (!state || family.empty()) return;
    const std::wstring caption = L"Achievement badges";
    insider_artwork::Request request{insider_artwork::Kind::Badges, family};
    const auto pick = chooseInsiderArtwork(state, state->window, caption + L" - " + title, request);
    std::optional<insider_artwork::Request> direct;
    std::wstring archive;
    if (pick == 1 || pick == 3) {
        request.replace = pick == 3;
        direct = request;
    } else if (pick == 2) {
        archive = choosePath(state->window, false, L"Choose the local achievement artwork ZIP",
            {nearby::shellDownloadsFolder(), L"Artwork packs", L"*.zip"});
        if (archive.empty()) return;
    } else return;
    if (state->artworkRunning.load()) {
        state->achievements.badgeStatus(family, L"Another artwork download is running. Try again when it finishes.", false);
        return;
    }
    startArtwork(state, artwork::achievements, caption + L" - " + title, archive,
        [state]() { state->achievements.refreshArtwork(); }, false, direct);
    if (state->artworkRunning.load()) {
        state->badgeDownloadFamily = family;
        state->achievements.badgeStatus(family, !direct ? L"Importing badges..." :
            direct->replace ? L"Downloading badges..." : L"Checking for missing badges...", true);
    } else {
        state->achievements.badgeStatus(family, L"Could not start. Please try again.", false);
    }
}

void requestSternAvatars(AppState *state, HWND owner, std::function<void()> refresh) {
    using namespace kiki::native;
    if (!state) return;
    const std::wstring title = L"Player avatars";
    insider_artwork::Request request{insider_artwork::Kind::Avatars, {}};
    const auto pick = chooseInsiderArtwork(state, owner, title, request);
    if (pick != 1 && pick != 3) return;
    request.replace = pick == 3;
    startArtwork(state, artwork::achievements, title, {}, std::move(refresh), false, request, owner);
}

void requestVenomTopperArtwork(AppState *state) {
    using namespace kiki::native;
    const auto *table = selectedSimpleTable(state);
    if (!table) return;
    const auto file = selectedTableFile(state, *table);
    if (!file.empty() && backglass::topperImageInstalled(file) &&
        !backglass::staticTopperImageInstalled(file)) return;
    const bool folder = companion_files::folderNamesPreferred(file, tableCompanionMode(state, file));
    const auto frame = std::filesystem::path(state->paths.dataRoot) / L"assets/venom_topper/frame.png";
    auto apply = [state, file, folder, frame]() {
        std::wstring error;
        if (!file.empty() && regularFile(file) && !backglass::topperImageInstalled(file)) {
            const auto target = backglass::topperImagePathFor(file, L".png", folder);
            if (regularFile(target) || !state->managedVpxLease.tableIni.empty()) {
                appendStatus(state, L"Venom is ready for Run ROM. Existing files and active VPX sessions were left alone.");
                return;
            }
            if (!backglass::installTopperImage(frame.wstring(), file,
                    "[Plugin.Kiki]\nTopperScreenRect=358,110,95,146\nTopperScreenRotation=90\n",
                    nullptr, &error, folder)) {
                notice::show(state->window, error.c_str(), L"Venom topper was not linked", MB_OK | MB_ICONWARNING);
                return;
            }
        }
        appendStatus(state, L"Venom topper artwork is ready for Run ROM.");
        refreshSelectedTopperState(state);
    };
    if (regularFile(frame.wstring())) { apply(); return; }
    if (choice::showConfirmation(state->window, L"Venom topper", L"Prepare the live Venom topper?",
        L"Gadget downloads one photo from Stern and prepares the screen frame on this PC. Existing table images are kept.",
        {choice::fileAction(1, ui_style::setup::Mark::Download, L"Download from Stern", L"Save for offline play")},
        L"Not now", dialogTheme(state)) != 1) return;
    startArtwork(state, {}, L"Venom topper", {}, std::move(apply), false, {}, nullptr,
                 artwork::PublicTopper::Venom);
}

void requestDndTopperArtwork(AppState *state, bool background) {
    using namespace kiki::native;
    state->artworkInstalled.dndTopper = artwork::installed(state->paths.dataRoot, artwork::dnd_topper);
    if (state->artworkInstalled.dndTopper) {
        state->dndTopperDownloadPending = false;
        return;
    }
    if (state->artworkRunning.load()) {
        state->dndTopperDownloadPending = !state->downloadingDndTopper;
        if (!background) appendStatus(state, L"The D&D topper download is queued or already running.");
        return;
    }
    state->dndTopperDownloadPending = false;
    std::wstring archive;
    std::optional<artwork::PublicTopper> photos;
    if (background) {
        // Saved live topper choices can be restored before account discovery.
        // Use the same three pinned photos as the manual download in either edition.
        photos = artwork::PublicTopper::Dungeons;
    } else {
        const int pick = choice::show(state->window, L"D&D topper artwork",
            L"Download the topper photos once",
            L"Three photos from Flip N Out Pinball (51 MB), saved for offline play.",
            {choice::fileAction(1, ui_style::setup::Mark::Download, L"Download photos", L"No sign-in needed"),
             choice::fileAction(2, ui_style::setup::Mark::Archive, L"Import downloaded ZIP", L"Use a pack copied from another computer"),
             choice::fileAction(3, ui_style::setup::Mark::Later, L"Not now", L"Keep your choice and download later")},
            1, dialogTheme(state));
        if (pick == 1) photos = artwork::PublicTopper::Dungeons;
        else if (pick != 2) {
            state->dndTopperDeferred = true;
            return;
        }
        if (pick == 2) {
            archive = choosePath(state->window, false, L"Choose the D&D topper artwork ZIP",
                {nearby::shellDownloadsFolder(), L"Artwork packs", L"*.zip"});
            if (archive.empty()) {
                state->dndTopperDeferred = true;
                return;
            }
        }
    }
    state->dndTopperDeferred = false;
    startArtwork(state, artwork::dnd_topper, L"D&D topper artwork", archive, {}, background, {}, nullptr, photos);
}

void finishArtwork(AppState *state, std::unique_ptr<ArtworkWorkResult> result) {
    if (state->artworkWorker.joinable()) state->artworkWorker.join();
    state->artworkRunning.store(false);
    const bool dndTopper = state->downloadingDndTopper;
    if (dndTopper && state->artworkCancel.load()) state->dndTopperDeferred = true;
    state->downloadingDndTopper = false;
    state->artworkProgress.close();
    auto continuation = std::move(state->artworkContinuation);
    state->artworkContinuation = {};
    if (state->closeAfterArtwork) {
        state->closeAfterArtwork = false;
        state->dndTopperDownloadPending = false;
        if (result->ok) {
            refreshArtworkInstalledState(state);
            refreshSelectedTopperState(state);
        }
        PostMessageW(state->window, WM_CLOSE, 0, 0);
        return;
    }
    if (!state->badgeDownloadFamily.empty()) {
        const std::wstring message = state->artworkCancel.load() ? L"Cancelled. Completed images are available offline." :
            !result->ok ? L"Could not finish. Retry or import a ZIP." :
            result->insider ? result->message : L"Badge pack imported. Images are available offline.";
        state->achievements.badgeStatus(state->badgeDownloadFamily, message, false);
        state->badgeDownloadFamily.clear();
    }
    if (result->insider) {
        // A cancellation or a rate limit can leave complete, usable images.
        if (result->saved) ++state->insiderArtworkRevision;
        if (continuation) continuation();
        if (state->artworkCancel.load()) {
            appendStatus(state, L"Artwork download cancelled. Completed images remain available.");
        } else if (result->ok) {
            appendStatus(state, result->message);
        } else {
            kiki::native::notice::show(state->window,
                (result->message + L"\r\n\r\nCompleted images are saved. Kiki artwork fills any gaps.").c_str(),
                L"Artwork download stopped", MB_OK | MB_ICONWARNING);
        }
    } else if (result->ok) {
        if (dndTopper) {
            state->artworkInstalled.dndTopper = kiki::native::artwork::installed(
                state->paths.dataRoot, kiki::native::artwork::dnd_topper);
            appendStatus(state, L"D&D topper photos are ready for offline use.");
        } else if (!result->venom) {
            ++state->insiderArtworkRevision;
            refreshArtworkInstalledState(state);
            showLaunchpad(state);
        }
        refreshSelectedTopperState(state);
        if (continuation) continuation();
    } else if (!state->artworkCancel.load()) {
        state->log.write(L"[artwork] " + result->message);
        if (state->artworkBackground) {
            appendStatus(state, L"D&D topper download failed. Your topper choice is saved; open Topper to retry. " + result->message);
        } else kiki::native::notice::show(state->window,
            (result->message + (result->venom ? L"\r\n\r\nOpen Topper to retry." :
                L"\r\n\r\nYou can retry or import the matching ZIP.")).c_str(),
            L"Artwork was not installed", MB_OK | MB_ICONWARNING);
    }
    if (state->dndTopperDownloadPending) {
        state->dndTopperDownloadPending = false;
        downloadEnabledTopperArtwork(state);
    }
}
}
