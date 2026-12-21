#include "KikiGadgetOperations.h"
#include "modules/updates/sources/FeedAccess.h"
#include "EditionUpdate.h"

namespace kiki::gadget_app {

bool saveUpdateSource(AppState *state) {
    const std::wstring feed = GetDlgItem(state->window, IdUpdateFeed)
        ? controlText(state->window, IdUpdateFeed)
        : state->workbench.updateFeed;
    kiki::native::update::BoundLink link;
    std::wstring error;
    if (!feed.empty() && !kiki::native::feed_access::permitted()) {
        setControlText(state->window, IdUpdateStatus,
                       L"The source was not saved.\r\n\r\n" + std::wstring(kiki::native::feed_access::kUnavailable));
        return false;
    }
    if (!feed.empty() &&
        !kiki::native::update::parseSignedFeedLink(feed, &link, &error)) {
        setControlText(state->window, IdUpdateStatus,
                       L"The source was not saved.\r\n\r\n" + error);
        return false;
    }
    state->workbench.updateFeed = kiki::native::feed_access::usable(feed);
    if (!kiki::native::workbench::saveSettings(state->paths, state->workbench,
                                                &error)) {
        setControlText(state->window, IdUpdateStatus, error);
        return false;
    }
    setControlText(state->window, IdUpdateStatus,
                   feed.empty() ? L"The saved update source was cleared."
                                : L"Signed update source saved. Choose Check for Updates whenever you want to compare this installation with the feed.");
    refreshRuntimeReadiness(state);
    return true;
}

const wchar_t *updateActionLabel(UpdateUiState state) {
    switch (state) {
        case UpdateUiState::NotConfigured: return L"Check for Updates";
        case UpdateUiState::Checking: return L"Checking...";
        case UpdateUiState::Available: return L"Update Now";
        case UpdateUiState::Downloading: return L"Updating...";
        case UpdateUiState::ReadyToRestart: return L"Update Now";
        case UpdateUiState::Installing: return L"Restarting...";
        case UpdateUiState::UpToDate: return L"Check for Updates";
        case UpdateUiState::Failed: return L"Check for Updates";
        case UpdateUiState::Idle: return L"Check for Updates";
    }
    return L"Check for Updates";
}

void setUpdateUi(AppState *state, UpdateUiState uiState,
                 const std::wstring &detail) {
    state->updateUiState = uiState;
    state->updateDetail = detail;
    HWND launchpad = GetDlgItem(state->window, IdSimpleUpdate);
    if (launchpad) {
        std::wstring action = updateActionLabel(uiState);
        SetWindowTextW(launchpad, action.c_str());
        EnableWindow(launchpad,
                     uiState != UpdateUiState::Checking &&
                         uiState != UpdateUiState::Downloading &&
                         uiState != UpdateUiState::Installing);
        InvalidateRect(launchpad, nullptr, TRUE);
    }
    HWND status = GetDlgItem(state->window, IdUpdateStatus);
    if (status) SetWindowTextW(status, detail.c_str());
    if (state->window) {
        InvalidateRect(state->window, nullptr, FALSE);
        UpdateWindow(state->window);
    }
}

void cleanupFinishedUpdates(AppState *state) {
    std::error_code failure;
    for (const auto &entry : fs::directory_iterator(state->paths.updateDirectory, failure)) {
        if (failure) break;
        if (entry.path().filename().wstring().rfind(L"pending-", 0) != 0) continue;
        std::wstring error;
        if (kiki::native::update::cleanupCompletedUpdate(
                (entry.path() / L"update.json").wstring(), state->paths.executable, &error))
            state->log.write(L"Removed completed update files: " + entry.path().wstring());
        else if (!error.empty()) state->log.write(error);
    }
}

bool recoverPreparedUpdate(AppState *state) {
    state->preparedUpdateHelper.clear();
    state->preparedUpdateJournal.clear();
    cleanupFinishedUpdates(state);
    // The old helper may still be exiting when the new GUI first starts.
    state->updateCleanupAt = GetTickCount64() + 5000;
    std::error_code failure;
    const fs::path updates(state->paths.updateDirectory);
    fs::path newest;
    for (const fs::directory_entry &entry : fs::directory_iterator(updates,
                                                                   failure)) {
        if (failure || !entry.is_directory(failure)) continue;
        const std::wstring leaf = entry.path().filename().wstring();
        if (leaf.rfind(L"pending-", 0) != 0 ||
            (!newest.empty() && leaf <= newest.filename().wstring()))
            continue;
        const fs::path helper = entry.path() / L"KikiUpdateHelper.exe";
        const fs::path journal = entry.path() / L"update.json";
        if (!kiki::native::regularFile(helper.wstring())) continue;
        // An edition's own update offers only the restart it prepared itself.
        if (kiki::edition_update::available() && !kiki::edition_update::acceptsPrepared(
                {state->paths.dataRoot, state->paths.executable, findVpxExecutable(state), {}, {}}, entry.path())) {
            state->log.write(L"Ignored saved update " + journal.wstring() + L": it is not the edition's current update.");
            continue;
        }
        std::wstring reason;
        if (!kiki::native::update::preparedUpdateApplies(
                journal.wstring(), state->paths.executable, &reason)) {
            state->log.write(L"Ignored saved update " + journal.wstring() + L": " + reason);
            continue;
        }
        /* Still "ready" after two helper starts means the install keeps
         * failing or the application never exited for it. Offering it a
         * third time is the infinite loop 0.169 testers reported, so set
         * it aside and say why instead. */
        if (kiki::native::update::preparedUpdateAttempts(
                entry.path().wstring()) >= 2) {
            const std::wstring hint =
                kiki::native::update::preparedUpdateFailureHint(
                    entry.path().wstring());
            std::wstring quarantined, quarantineError;
            if (!kiki::native::update::quarantinePreparedUpdate(
                    entry.path().wstring(), &quarantined, &quarantineError)) {
                state->log.write(quarantineError);
                continue;
            }
            state->log.write(L"Set a repeatedly failing update aside: " +
                             quarantined);
            const std::wstring detail = hint.empty()
                ? std::wstring(
                      L"Kiki never finished closing for the installer, or "
                      L"the installer could not run.")
                : hint;
            kiki::native::notice::show(
                state->window,
                (L"A downloaded update could not be installed after two "
                 L"attempts, so Kiki set it aside.\r\n\r\nLast detail:\r\n" +
                 detail +
                 L"\r\n\r\nUse Check for Updates to download it again.")
                    .c_str(),
                L"Update was set aside", MB_OK | MB_ICONWARNING);
            continue;
        }
        newest = entry.path();
    }
    if (newest.empty()) return false;
    state->preparedUpdateHelper =
        (newest / L"KikiUpdateHelper.exe").wstring();
    state->preparedUpdateJournal = (newest / L"update.json").wstring();
    setUpdateUi(state, UpdateUiState::Available,
                L"A verified update is already downloaded and ready. Choose Update Now to install it and restart Kiki.");
    return true;
}

void showUpdateProgress(
    AppState *state,
    const kiki::native::update_progress::State &progressState) {
    if (state->updateCancelRequested.load()) return;
    if (!state->updateProgress.visible() &&
        !state->updateProgress.show(GetModuleHandleW(nullptr), state->window,
                                    L"Kiki Update",
                                    state->workbench.launchpadPalette, [state] {
                                        state->updateCancelRequested.store(true);
                                        state->updateProgress.disableCancel();
                                        state->updateProgress.setStatus(L"Cancelling update", L"Waiting for the current operation to stop safely. No update will be installed.");
                                    }))
        return;
    if (state->updateUiState == UpdateUiState::Installing) state->updateProgress.disableCancel();
    state->updateProgress.setStatus(
        state->updateUiState == UpdateUiState::Checking ? L"Checking for updates" : L"Updating kiki-gadget",
        kiki::native::update_progress::description(progressState));
    if (kiki::native::update_progress::isDeterminate(progressState))
        state->updateProgress.setPercent(
            kiki::native::update_progress::percentage(progressState));
    else
        state->updateProgress.setIndeterminate();
}

void closeUpdateProgress(AppState *state) {
    state->updateProgress.close();
}

}  // namespace kiki::gadget_app
