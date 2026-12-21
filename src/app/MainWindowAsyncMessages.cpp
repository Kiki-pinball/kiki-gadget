#include "KikiGadgetOperations.h"
#include "ForumSessionRefresh.h"

namespace kiki::gadget_app {

bool handleMainWindowAsyncMessage(AppState *state, UINT message,
                                  LPARAM lParam) {
    HWND window = state ? state->window : nullptr;
    switch (message) {
    case kNodeLcdProgressMessage: {
        std::unique_ptr<ArtworkWorkResult> result(reinterpret_cast<ArtworkWorkResult *>(lParam));
        if (state && result) {
            state->nodeLcdProgress.setStatus(result->message,
                result->message.find(L"Villain Vision cache") != std::wstring::npos
                    ? L"One-time setup for 3,325 TV images" : L"Villain Vision • 3,325 TV images");
            state->nodeLcdProgress.setPercent(result->percent);
        }
        return true;
    }
    case kNodeLcdFinishedMessage:
        if (state) finishNodeLcdBank(state, std::unique_ptr<ArtworkWorkResult>(reinterpret_cast<ArtworkWorkResult *>(lParam)));
        else delete reinterpret_cast<ArtworkWorkResult *>(lParam);
        return true;
    case kForumSessionsRefreshedMessage:
        finishForumSessionRefresh(state, reinterpret_cast<std::wstring *>(lParam));
        return true;
    case kTableScriptFinishedMessage: {
        std::unique_ptr<TableScriptResult> result(reinterpret_cast<TableScriptResult *>(lParam));
        if (!state) return true;
        if (state->tableScriptWorker.joinable()) state->tableScriptWorker.join();
        state->tableScriptRunning = false;
        if (RemovePropW(state->window, L"CloseAfterTableInspection")) {
            PostMessageW(state->window, WM_CLOSE, 0, 0);
            return true;
        }
        finishImportedRomSelection(state, *result);
        return true;
    }
    case kArtworkProgressMessage: {
        std::unique_ptr<ArtworkWorkResult> update(reinterpret_cast<ArtworkWorkResult *>(lParam));
        if (state && !state->artworkCancel.load()) {
            state->artworkProgress.setStatus(update->message, L"Saved in KikiData for offline use");
            state->artworkProgress.setPercent(update->percent);
            if (!state->badgeDownloadFamily.empty())
                state->achievements.badgeStatus(state->badgeDownloadFamily, update->message, true);
        }
        return true;
    }
    case kArtworkFinishedMessage:
        if (state) finishArtwork(state, std::unique_ptr<ArtworkWorkResult>(reinterpret_cast<ArtworkWorkResult *>(lParam)));
        else delete reinterpret_cast<ArtworkWorkResult *>(lParam);
        return true;
    case kVpxSetupStatusMessage: {
        std::unique_ptr<std::wstring> status(
            reinterpret_cast<std::wstring *>(lParam));
        if (state && status) {
            SetWindowTextW(GetDlgItem(window, IdSimpleVpxStatus),
                           status->c_str());
            state->vpxSetupProgress.setStatus(L"Installing Kiki... Please wait", *status);
            if (state->vpxSetupInline) SetWindowTextW(state->vpxSetupStatusTarget, status->c_str());
        }
        return true;
    }
    case kVpxSetupFinishedMessage:
        if (state)
            finishVpxSetup(
                state, std::unique_ptr<VpxSetupResult>(
                           reinterpret_cast<VpxSetupResult *>(lParam)));
        else
            delete reinterpret_cast<VpxSetupResult *>(lParam);
        return true;
    case kExtractionProgressMessage: {
        std::unique_ptr<kiki::native::extract::Progress> progress(
            reinterpret_cast<kiki::native::extract::Progress *>(lParam));
        if (state && progress) updateExtractionProgress(state, *progress);
        return true;
    }
    case kExtractionFinishedMessage:
        if (state)
            finishExtractionWork(
                state, std::unique_ptr<ExtractionWorkResult>(
                           reinterpret_cast<ExtractionWorkResult *>(lParam)));
        else
            delete reinterpret_cast<ExtractionWorkResult *>(lParam);
        return true;
    case kAutoStartMessage:
        if (!state || !state->setupReady()) return true;
        startRuntime(state);
        if (state && state->displayOnly && state->runtime->running()) {
            state->workspaceWindows.showRom();
            ShowWindow(window, SW_HIDE);
        }
        return true;
    case kUpdateWorkFinishedMessage:
        if (state)
            finishUpdateWork(
                state, std::unique_ptr<UpdateWorkResult>(
                           reinterpret_cast<UpdateWorkResult *>(lParam)));
        else
            delete reinterpret_cast<UpdateWorkResult *>(lParam);
        return true;
    case kUpdateProgressMessage: {
        std::unique_ptr<kiki::native::update_progress::State> progress(
            reinterpret_cast<kiki::native::update_progress::State *>(
                lParam));
        if (state && progress) showUpdateProgress(state, *progress);
        return true;
    }
    case kShowReleaseNotesMessage:
        if (state) showPendingReleaseNotes(state);
        return true;
    case kiki::native::workspace::kRomWindowClosedMessage:
        if (state) stopRuntime(state);
        if (state && state->displayOnly) closeMainWindow(state);
        return true;
    case kiki::native::workspace::kOpenLogsMessage:
        if (state) showLogsMenu(state);
        return true;
    case kiki::native::workspace::kManagedVpxLaunchMessage:
        if (state) runInVpxAction(state);
        return true;
        default:
            return false;
    }
}

}  // namespace kiki::gadget_app
