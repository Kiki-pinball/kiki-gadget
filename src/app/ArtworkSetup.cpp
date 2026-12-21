#include "KikiGadgetOperations.h"
#include "modules/launchpad/artwork/ArtworkDownload.h"
#include "modules/launchpad/artwork/InsiderArtworkDownload.h"
#include <optional>
#include "../modules/game_library/paths/NearbyFolder.h"

namespace kiki::gadget_app {
void refreshArtworkInstalledState(AppState *state) {
    if (!state) return;
    using namespace kiki::native;
    state->artworkInstalled.dndTopper =
        artwork::installed(state->paths.dataRoot, artwork::dnd_topper);
    state->artworkInstalled.achievements =
        artwork::installed(state->paths.dataRoot, artwork::achievements);
}

namespace {
void startArtwork(AppState *state, kiki::native::artwork::Pack pack,
                  const std::wstring &title, const std::wstring &archive,
                  std::function<void()> continuation, bool background,
                  std::optional<kiki::native::insider_artwork::Request> direct = {},
                  HWND owner = nullptr) {
    using namespace kiki::native;
    if (state->artworkRunning.load()) {
        appendStatus(state, L"An artwork download is already running. Try again when it finishes.");
        return;
    }
    state->artworkBackground = background;
    state->downloadingDndTopper = std::wstring_view(pack.id) == artwork::dnd_topper.id;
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
    state->artworkWorker = std::thread([state, pack, archive, direct, data]() {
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
            if (direct) {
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

void requestSternBadges(AppState *state, const std::string &family, const std::wstring &title) {
    using namespace kiki::native;
    if (!state || family.empty()) return;
    const std::wstring caption = L"Achievement badges";
    const auto pick = choice::showConfirmation(state->window, caption, L"Download badges for " + title + L"?",
        L"Gadget requests only missing images for this game from Stern, one at a time. "
        L"Your player data stays on this computer.",
        {choice::fileAction(1, ui_style::setup::Mark::Download, L"Download from Stern", L"Save this game's badges for offline use"),
         choice::fileAction(2, ui_style::setup::Mark::Archive, L"Import local ZIP", L"Use an existing legacy badge pack on this computer")},
        L"Keep the current artwork", dialogTheme(state));
    if (pick != 1 && pick != 2) return;
    std::optional<insider_artwork::Request> direct;
    std::wstring archive;
    if (pick == 1) {
        direct = insider_artwork::Request{insider_artwork::Kind::Badges, family};
    } else {
        archive = choosePath(state->window, false, L"Choose the local achievement artwork ZIP",
            {nearby::shellDownloadsFolder(), L"Artwork packs", L"*.zip"});
        if (archive.empty()) return;
    }
    if (state->artworkRunning.load()) {
        state->achievements.badgeStatus(family, L"Another artwork download is running. Try again when it finishes.", false);
        return;
    }
    startArtwork(state, artwork::achievements, caption + L" - " + title, archive,
        [state]() { state->achievements.refreshArtwork(); }, false, direct);
    if (state->artworkRunning.load()) {
        state->badgeDownloadFamily = family;
        state->achievements.badgeStatus(family, direct ? L"Checking for missing badges..." : L"Importing badges...", true);
    } else {
        state->achievements.badgeStatus(family, L"Could not start. Please try again.", false);
    }
}

void requestSternAvatars(AppState *state, HWND owner, std::function<void()> refresh) {
    using namespace kiki::native;
    if (!state) return;
    const std::wstring title = L"Player avatars";
    const std::vector<choice::Item> options{
        choice::fileAction(1, ui_style::setup::Mark::Download, L"Download from Stern", L"Add the images to your offline avatar picker")};
    const auto pick = choice::showConfirmation(owner, title, L"Download the Stern avatar gallery?",
        L"Avatars are shared across games. Gadget requests only missing images, one at a time. "
        L"Your player data stays on this computer.", options, L"Keep the current gallery", dialogTheme(state));
    if (pick != 1) return;
    startArtwork(state, artwork::achievements, title, {}, std::move(refresh), false,
        insider_artwork::Request{insider_artwork::Kind::Avatars, {}}, owner);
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
    if (background && !state->sharedAccess) return;
    if (!background) {
        int pick = 2;
        if (state->sharedAccess) {
            pick = choice::show(state->window, L"D&D topper artwork",
                L"Download the topper photos once",
                std::to_wstring((artwork::dnd_topper.bytes + 1048575) / 1048576) +
                    L" MB from Google Drive, saved for offline use and future Gadget updates.",
                {choice::fileAction(1, ui_style::setup::Mark::Download, L"Download", L"Install the D&D topper photos"),
                 choice::fileAction(2, ui_style::setup::Mark::Archive, L"Import downloaded ZIP", L"Use a pack copied from another computer"),
                 choice::fileAction(3, ui_style::setup::Mark::Later, L"Not now", L"Keep your choice and download later")},
                1, dialogTheme(state));
        }
        if (pick != 1 && pick != 2) return;
        if (pick == 2) {
            archive = choosePath(state->window, false, L"Choose the D&D topper artwork ZIP",
                {nearby::shellDownloadsFolder(), L"Artwork packs", L"*.zip"});
            if (archive.empty()) return;
        }
    }
    startArtwork(state, artwork::dnd_topper, L"D&D topper artwork", archive, {}, background);
}

void finishArtwork(AppState *state, std::unique_ptr<ArtworkWorkResult> result) {
    if (state->artworkWorker.joinable()) state->artworkWorker.join();
    state->artworkRunning.store(false);
    const bool dndTopper = state->downloadingDndTopper;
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
            appendStatus(state, L"D&D topper photos are ready for the next launch.");
        } else {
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
            (result->message + L"\r\n\r\nYou can retry or import the matching ZIP.").c_str(),
            L"Artwork was not installed", MB_OK | MB_ICONWARNING);
    }
    if (state->dndTopperDownloadPending) {
        state->dndTopperDownloadPending = false;
        downloadEnabledTopperArtwork(state);
    }
}
}
