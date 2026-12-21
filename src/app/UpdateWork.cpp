#include "KikiGadgetOperations.h"
#include "UpdateChecklist.h"
#include "modules/updates/sources/FeedAccess.h"

namespace kiki::gadget_app {

static void checklistResult(AppState *state, const std::wstring &summary,
                            const std::wstring &gadget, bool warning) {
    const auto message = summary.empty() ? gadget : summary + L"\r\n\r\n" + gadget;
    state->log.write(L"[updates] " + message);
    native::notice::show(state->window, message.c_str(), L"Update results",
        MB_OK | (warning ? MB_ICONWARNING : MB_ICONINFORMATION));
}

static void startUpdateWork(AppState *state, bool apply, UpdateScope scope,
                            const std::wstring &acceptedFeed, const std::wstring &batch = {}, bool warning = false,
                            bool support = false) {
    if (state->closeDeadline) return;  // closing: start no new work
    // An edition with its own update source has no signed update work: its
    // checklist checks, finishes and restarts.
    if (kiki::edition_update::available()) {
        showUpdateChecklist(state);
        return;
    }
    if (state->updateWorkRunning.load()) {
        if (!batch.empty()) checklistResult(state,batch,L"Kiki Gadget skipped. An update is already running.",true);
        return;
    }
    if (state->updateWorker.joinable()) state->updateWorker.join();
    if (!native::feed_access::permitted()) {
        if (!batch.empty()) checklistResult(state,batch,L"Kiki Gadget skipped. " + std::wstring(native::feed_access::kUnavailable),false);
        else native::notice::show(state->window, native::feed_access::kUnavailable,
                                  L"Updates are unavailable", MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (!saveUpdateSource(state)) {
        if (!batch.empty()) checklistResult(state,batch,L"Kiki Gadget failed. The update settings could not be saved.",true);
        return;
    }
    if (state->workbench.updateFeed.empty()) {
        if (!batch.empty()) {
            checklistResult(state,batch,L"Kiki Gadget failed. No signed update source is configured.",true);
            return;
        }
        kiki::native::notice::show(
            state->window,
            L"This build does not contain a signed update source. Kiki left everything unchanged.",
            L"Updates are not configured", MB_OK | MB_ICONINFORMATION);
        return;
    }
    CommandLine command;
    command.updateLink = acceptedFeed.empty() ? state->workbench.updateFeed : acceptedFeed;
    command.applyUpdate = apply;
    command.deferUpdateRestart = apply;
    command.includeVpxPackage = support;
    command.allowStableSignedFeed = true;
    command.updateScope = scope;
    if (GetDlgItem(state->window, IdPublisherKey))
        state->workbench.publisherKeyOverride =
            controlText(state->window, IdPublisherKey);
    command.publisherKeyPath = state->workbench.publisherKeyOverride;
    kiki::native::workbench::saveSettings(state->paths, state->workbench,
                                           nullptr);
    setUpdateUi(state,
                apply ? UpdateUiState::Downloading
                      : UpdateUiState::Checking,
                apply ? L"Downloading and verifying the signed update."
                      : L"Checking the signed update feed and comparing it with the installed files...");
    state->updateCancelRequested.store(false);
    showUpdateProgress(
        state,
        {kiki::native::update_progress::Phase::CheckingFeed, {}, 0, 0});
    state->updateWorkRunning.store(true);
    state->updateWorker = std::thread([state, command, apply, batch, warning]() {
        auto result = std::make_unique<UpdateWorkResult>();
        result->apply = apply;
        result->checklistSummary = batch;
        result->checklistWarning = warning;
        const HWND window = state->window;
        const UpdateProgressCallback progress =
            [window](const kiki::native::update_progress::State &value) {
                auto posted = std::make_unique<
                    kiki::native::update_progress::State>(value);
                if (PostMessageW(window, kUpdateProgressMessage, 0,
                                 reinterpret_cast<LPARAM>(posted.get())))
                    posted.release();
            };
        try {
            result->code = checkUpdate(state, command, &result->summary, progress);
        } catch (const std::exception &failure) {
            result->code = 1;
            result->summary.failureDetail = native::wide(failure.what());
        }
        if (!PostMessageW(state->window, kUpdateWorkFinishedMessage, 0,
                          reinterpret_cast<LPARAM>(result.get())))
            return;
        result.release();
    });
}

void beginUpdateWork(AppState *state, bool apply, UpdateScope scope) {
    startUpdateWork(state,apply,scope,{});
}
void startChecklistGadgetUpdate(AppState *state,const std::wstring &acceptedFeed,
                                const std::wstring &summary,bool warning,bool support) {
    startUpdateWork(state,true,UpdateScope::Frontend,acceptedFeed,summary,warning,support);
}

void offerUpdateNow(AppState *state) {
    std::wstring releaseNotes = state->updateReleaseNotes;
    if (releaseNotes.empty()) {
        kiki::native::release_descriptions::Description localNotes;
        if (kiki::native::release_descriptions::loadEmbedded(
                kiki::native::release_descriptions::Component::Gadget,
                &localNotes, nullptr))
            releaseNotes =
                kiki::native::release_descriptions::formatForPrompt(
                    localNotes, state->updateReleaseVersion);
    }
    std::wstring prompt = state->updateReleaseVersion.empty()
        ? L"A verified Kiki update is downloaded and ready.\r\n\r\nUpdate now?"
        : L"Kiki " + state->updateReleaseVersion +
              L" is available.\r\n\r\n" + releaseNotes +
              L"\r\n\r\nUpdate Gadget now? If the new version needs a matching VPX plugin and runtime, they will be installed together. Close Visual Pinball before continuing.";
    if (kiki::native::notice::show(state->window, prompt.c_str(), L"Update found",
                    MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    if (!state->preparedUpdateHelper.empty() &&
        !state->preparedUpdateJournal.empty()) {
        startPreparedUpdate(state);
    } else {
        beginUpdateWork(state, true, state->updateScope);
    }
}

void finishUpdateWork(AppState *state,
                      std::unique_ptr<UpdateWorkResult> result) {
    if (state->updateWorker.joinable()) state->updateWorker.join();
    state->updateWorkRunning.store(false);
    const bool batch = result && !result->checklistSummary.empty();
    if (state->updateCancelRequested.exchange(false)) {
        if (batch) {
            closeUpdateProgress(state);
            setUpdateUi(state, UpdateUiState::Idle, L"Gadget update cancelled.");
            checklistResult(state,result->checklistSummary,L"Kiki Gadget skipped. Download cancelled.",true);
            return;
        }
        closeUpdateProgress(state);
        setUpdateUi(state, UpdateUiState::Idle, L"Update cancelled. No update was installed.");
        return;
    }
    if (!result || result->code != 0) {
        closeUpdateProgress(state);
        if (batch) {
            auto reason = result->summary.failureDetail;
            if (reason.empty()) reason = L"The updater did not report a reason.";
            setUpdateUi(state,UpdateUiState::Idle,reason);
            checklistResult(state,result->checklistSummary,L"Kiki Gadget failed. " + reason,true);
            return;
        }
        if (result && result->summary.downgradeRefused) {
            // Downgrade protection is not a failure: report that no update
            // is on offer and say why the feed's release was refused.
            const std::wstring message =
                L"No updates found.\r\n\r\n" + result->summary.failureDetail;
            setUpdateUi(
                state, UpdateUiState::Idle,
                L"The signed feed lists an older release than this installation has already seen. No update was offered.");
            kiki::native::notice::show(state->window, message.c_str(),
                        L"No update was offered",
                        MB_OK | MB_ICONINFORMATION);
            return;
        }
        {
            const std::wstring detail =
                result && !result->summary.failureDetail.empty()
                    ? result->summary.failureDetail
                    : L"The update check did not return an exact reason.";
            const std::wstring message =
                L"Kiki could not complete the update check.\r\n\r\nReason:\r\n" +
                detail + L"\r\n\r\nNo files were changed.";
            setUpdateUi(state, UpdateUiState::Idle,
                        L"The update check failed: " + detail);
            kiki::native::notice::show(state->window, message.c_str(),
                        L"Could not check for updates",
                        MB_OK | MB_ICONWARNING);
        }
        return;
    }
    UpdateCheckSummary &summary = result->summary;
    state->updateReleaseVersion = summary.releaseVersion;
    state->updateReleaseNotes = summary.description;
    state->updateScope = summary.scope;
    if (!result->apply || summary.preparedJournal.empty()) {
        closeUpdateProgress(state);
        if (!summary.changedComponents) {
            completeAvailableUpdate(state,native::update_availability::Kind::Gadget,
                L"gadget",summary.releaseVersion);
            setUpdateUi(state, UpdateUiState::Idle,
                        L"No updates found. You are using the latest version.");
            if (batch) {
                checklistResult(state,result->checklistSummary,L"Kiki Gadget is already current.",result->checklistWarning);
                return;
            }
            const std::wstring message =
                L"No updates found.\r\n\r\nYou are using the latest version of Kiki (" +
                summary.releaseVersion + L").";
            kiki::native::notice::show(state->window, message.c_str(), L"Kiki is up to date",
                        MB_OK | MB_ICONINFORMATION);
            return;
        }
        if (batch) {
            setUpdateUi(state,UpdateUiState::Idle,L"The Gadget update was not prepared.");
            checklistResult(state,result->checklistSummary,L"Kiki Gadget failed. The update was not prepared.",true);
            return;
        }
        setUpdateUi(state, UpdateUiState::Available,
                    L"Kiki " + summary.releaseVersion + L" is available.");
        offerUpdateNow(state);
        return;
    }
    state->preparedUpdateHelper = summary.preparedHelper;
    state->preparedUpdateJournal = summary.preparedJournal;
    const fs::path stagedNotes =
        fs::path(summary.preparedJournal).parent_path() / L"release-notes.txt";
    if (!writeSmallUtf8File(
            stagedNotes.wstring(), summary.releaseVersion + L"\n" +
                                      summary.description))
        state->log.write(L"The update is ready, but release notes could not be staged.");
    if (batch) {
        closeUpdateProgress(state);
        checklistResult(state,result->checklistSummary,L"Kiki Gadget " + summary.releaseVersion +
            L" is ready to install. Gadget will restart when you close this message.",result->checklistWarning);
    }
    startPreparedUpdate(state);
}

}  // namespace kiki::gadget_app
