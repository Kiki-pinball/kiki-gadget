#include "../KikiGadgetOperations.h"
#include "app/GadgetVersionText.h"
#include "GuidedSetupNotices.h"
#include "GuidedSetupPages.h"
#include "modules/updates/sources/RuntimeUpdates.h"
#include "modules/game_import/package/Package.h"
#include "modules/diagnostics/led_replay/PreviousRuntime.h"
#include "../EditionUpdate.h"
#include "../GameUpdates.h"
#include "../UpdatePreviewWindow.h"

#include <fstream>

namespace kiki::gadget_app {

void setVpxSetupUi(AppState *state, bool running) {
    state->vpxSetupRunning.store(running);
    SetWindowTextW(GetDlgItem(state->window, IdSimpleVpxBrowse),
                   running ? L"Installing..." : L"VPX...");
    if (running) {
        KillTimer(state->window, kGuidedSetupGlowTimer);
        InvalidateRect(state->window, nullptr, FALSE);
        SetWindowTextW(GetDlgItem(state->window, IdSimpleGuidedSetup),
                       L"Installing Kiki...");
        state->vpxSetupProgress.setStatus(L"Installing Kiki... Please wait",
                                         L"Preparing the installation...");
        // Options owns its repair dialog, so progress stays above the settings window.
        HWND owner = state->vpxSetupInline ? GetParent(state->vpxSetupStatusTarget) : state->window;
        state->vpxSetupProgress.show(GetModuleHandleW(nullptr), owner ? owner : state->window,
            state->guidedSetupActive ? L"Guided Setup" :
                state->vpxSetupInline ? L"Repair VPX support" : L"Installing Kiki",
            state->workbench.launchpadPalette, {},
            native::progress_popup::OwnerMode::BlockInput,
            state->guidedSetupActive ? native::progress_popup::Presentation::GuidedSetup
                                     : native::progress_popup::Presentation::Standard);
        state->vpxSetupProgress.setIndeterminate(!state->guidedSetupActive);
    } else {
        state->vpxSetupProgress.close();
        refreshVpxStatus(state);
    }
    for (int id : {IdSimpleVpxBrowse, IdSimpleRuntimeBrowse,
                   IdSimpleTablesBrowse, IdSimpleGuidedSetup, IdOpenLibrary,
                   IdSimpleTroubleshooting, IdSimpleUpdate})
        EnableWindow(GetDlgItem(state->window, id), !running);
}

void finishVpxSetup(AppState *state,
                    std::unique_ptr<VpxSetupResult> result, std::wstring *checklistIssue) {
    if (state->vpxSetupWorker.joinable()) state->vpxSetupWorker.join();
    setVpxSetupUi(state, false);
    if (result && !result->requiredGadgetVersion.empty()) {
        const bool guided = state->guidedSetupActive;
        state->guidedSetupActive = false;
        state->vpxSetupInline = false;
        bool update = false;
        if (guided) {
            guided_setup::VpxChoice page;
            if (page.createUpdate(state->window, state->workbench.launchpadPalette, result->error))
                page.run(state->window, page.primary);
            update = page.result == guided_setup::Offer::Update;
        } else {
            update = kiki::native::choice::show(state->window, L"Update Gadget first",
                L"This plugin package needs a newer Gadget", result->error,
                {{1, L"Update Gadget", L"Continue this plugin update after Gadget restarts"},
                 {2, L"Later", L"Keep the current installation"}}, 1, dialogTheme(state)) == 1;
        }
        if (update) {
            WritePrivateProfileStringW(L"updates", L"resume-plugin-after", result->requiredGadgetVersion.c_str(), state->paths.configFile.c_str());
            beginUpdateWork(state, false, UpdateScope::Frontend);
        }
        return;
    }
    state->nextAvailableUpdateCheck = 0;
    if (!result || !result->ok) {
        const std::wstring error = result && !result->error.empty()
            ? result->error : L"VPX support setup failed.";
        state->log.write(L"[vpx-setup] failed: " + error);
        refreshVpxStatus(state);
        if (state->vpxSetupInline) SetWindowTextW(state->vpxSetupStatusTarget, error.c_str());
        else guided_setup::prompt(state->guidedSetupActive, state->window, error.c_str(),
            L"VPX setup failed", MB_OK | MB_ICONERROR, guided_setup::attention);
        state->vpxSetupInline = false;
        state->guidedSetupActive = false;
        cancelPendingAddGame(state);
        if (result && result->offerUpdateCheck &&
            kiki::native::notice::show(state->window, L"Check for a Gadget update now?", L"Update Gadget",
                                       MB_YESNO | MB_ICONQUESTION) == IDYES)
            showUpdateChecklist(state);
        return;
    }
    if (!result->installedVpxExecutable.empty()) {
        std::wstring saveError;
        if (!rememberSelectedVpxExecutable(
                state, result->installedVpxExecutable, &saveError)) {
            if(checklistIssue)*checklistIssue = L"Could not save the Visual Pinball path. " + saveError;
            state->log.write(L"[setup] installed VPX was not remembered: " +
                             saveError);
        }
    }
    native::vpxsetup::cleanDeferredFiles(findVpxExecutable(state), state->paths.configFile);
    if (!result->deferredCleanup.empty()) {
        result->successMessage += L"\r\n\r\nSome temporary files are still in use. Gadget will retry cleanup at startup or during the next installation.";
        for (const auto &path : result->deferredCleanup) {
            kiki::native::package::FileDigests digest;
            if (kiki::native::package::hashFile(path, &digest, nullptr))
                WritePrivateProfileStringW(L"plugin-cleanup", path.c_str(),
                    kiki::native::wide(digest.sha256).c_str(), state->paths.configFile.c_str());
            state->log.write(L"[vpx-setup] deferred cleanup: " + path);
        }
    }
    // A combined update has installed the next Gadget's engine. Its normal
    // startup probe must run in that executable, after the staged restart.
    if (result->probeAfterRestart) {
        state->log.write(L"[vpx-setup] matched runtime awaits the new Gadget's startup probe");
        return;
    }
    const std::wstring installedVpx = findVpxExecutable(state);
    adoptInstalledVpxRuntime(state, installedVpx);
    refreshVpxStatus(state);
    if (!state->probe.ready) {
        const std::wstring detail =
            L"Kiki installed the selected files, but the runtime installation did not pass its load check:\r\n\r\n" +
            state->probe.detail;
        state->log.write(L"[vpx-setup] installed runtime failed probe: " +
                         state->probe.detail);
        if (checklistIssue) *checklistIssue += L"\r\n" + detail;
        else if (state->vpxSetupInline) SetWindowTextW(state->vpxSetupStatusTarget, detail.c_str());
        else guided_setup::prompt(state->guidedSetupActive, state->window, detail.c_str(),
                    L"Installed runtime needs attention",
                    MB_OK | MB_ICONWARNING, guided_setup::attention);
        state->vpxSetupInline = false;
        state->guidedSetupActive = false;
        cancelPendingAddGame(state);
        return;
    }
    completeAvailableUpdate(state,native::update_availability::Kind::Plugin,
        L"plugin:"+installedVpx,result->installedPackageSha256);
    if (state->vpxSetupInline) {
        SetWindowTextW(state->vpxSetupStatusTarget,
            result->successMessage.empty() ? L"Matched VPX support package installed." : result->successMessage.c_str());
        state->vpxSetupInline = false;
        return;
    }
    ensureSelectedTableConfiguration(state, false);
    if (result->offerRepair) {
        state->guidedSetupActive = false;
        InvalidateRect(GetDlgItem(state->window, IdSimpleGuidedSetup), nullptr,
                       TRUE);
        // An edition's own support says what it found, helper warnings included.
        const std::wstring current = kiki::edition_update::available() && !result->successMessage.empty()
            ? result->successMessage
            : L"The newest matched plugin/runtime package is already installed. No update is needed.";
        if (kiki::native::notice::show(
                state->window,
                (current + L"\r\n\r\nReinstall it anyway as a repair?").c_str(),
                L"Kiki VPX support is up to date",
                MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES)
            updateLatestVpxPackage(state, true);
        continuePendingAddGame(state);
        return;
    }
    if (checklistIssue) {
        state->guidedSetupActive = false;
        continuePendingAddGame(state);
        return;
    }
    std::wstring message = !result->successMessage.empty()
        ? result->successMessage : L"Kiki's newest matched VPX support package is installed.";
    if (!result->changedFiles.empty()) {
        message += L"\r\n\r\nFiles updated:";
        const fs::path vpxRoot(installedVpx);
        const fs::path installRoot = vpxRoot.parent_path();
        for (const std::wstring &changed : result->changedFiles) {
            std::error_code relativeError;
            fs::path shown = fs::relative(fs::path(changed), installRoot,
                                          relativeError);
            message += L"\r\n  • " +
                (relativeError ? fs::path(changed).filename().wstring()
                               : shown.wstring());
        }
    }
    if (state->guidedSetupActive) {
        appendStatus(state, message);
    } else {
        native::notice::show(state->window, message.c_str(), L"VPX support is ready", MB_OK | MB_ICONINFORMATION);
    }
    state->guidedSetupActive = false;
    InvalidateRect(GetDlgItem(state->window, IdSimpleGuidedSetup), nullptr,
                   TRUE);
    continuePendingAddGame(state);
}

bool installEditionSupport(AppState *state, const std::wstring &executable, bool guided, bool repair,
                           bool offerRepairIfCurrent, bool confirmed) {
    if (!kiki::edition_update::available()) return false;
    const auto stop = [&](const std::wstring &message, const wchar_t *title) {
        state->vpxSetupInline = false;
        guided_setup::prompt(guided, state->window, message.c_str(), title, MB_OK | MB_ICONINFORMATION,
                             guided_setup::attention);
        state->guidedSetupActive = false;
        cancelPendingAddGame(state);
        return true;
    };
    if (gameUpdateBusy(state))
        return stop(L"Finish the running game, installation or download before installing VPX support.",
                    L"Gadget is busy");
    const kiki::edition_update::Setup setup{fs::path(state->paths.dataRoot), fs::path(state->paths.executable),
                                            fs::path(executable), {}, {}};
    const auto source = kiki::edition_update::supportSource(setup);
    if (!source.problem.empty()) return stop(source.problem, L"Install Kiki support for VPX");
    const auto pluginDirectory = native::vpxsetup::pluginDirectory(executable);
    const std::wstring origin = source.folder.empty()
        ? L"the package of Gadget " + kiki::native::wide(KIKI_GADGET_VERSION) + L" in the Shared Library"
        : L"the package this copy of Gadget came from:\r\n" + source.folder +
              L"\r\n(if that folder does not match this Gadget, the package of this version in the Shared Library)";
    const std::wstring prompt =
        executable + L"\r\n\r\nKiki will " + (repair ? L"reinstall" : L"install") +
        L" the VPX plugin, runtime and their files from " + origin +
        L"\r\n\r\nDestination:\r\n" + pluginDirectory +
        L"\r\n\r\nThe helper files of your prepared games are refreshed as well. This step will not update "
        L"Visual Pinball or change your tables. Existing Kiki support files in that destination may be replaced. Continue?";
    const int answer = (state->vpxSetupInline || confirmed) ? IDYES : guided_setup::prompt(guided,
        state->window, prompt.c_str(), repair ? L"Repair Kiki VPX support package" : L"Install Kiki support for VPX",
        MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2, guided_setup::support);
    if (answer != IDYES) {
        state->vpxSetupInline = false;
        state->guidedSetupActive = false;
        cancelPendingAddGame(state);
        return true;
    }
    state->guidedSetupActive = guided;
    if (state->vpxSetupWorker.joinable()) state->vpxSetupWorker.join();
    setVpxSetupUi(state, true);
    const VpxSetupContext context{state->paths, executable, &state->log, state->window, state->probe.path};
    state->vpxSetupWorker = std::thread([context, setup, repair, offerRepairIfCurrent]() {
        auto result = std::make_unique<VpxSetupResult>();
        const std::atomic<bool> cancel{false};
        setAsidePreviousRuntime(context);
        auto installed = kiki::edition_update::installSupport(setup, repair, cancel,
            [&](const kiki::native::update_progress::Activity &activity) { vpxSetupStatus(context, activity.phase); });
        result->ok = installed.ok;
        result->error = installed.error;
        result->offerUpdateCheck = installed.offerUpdate;
        result->changedFiles = std::move(installed.changedFiles);
        result->deferredCleanup = std::move(installed.deferredCleanup);
        result->successMessage = installed.message;
        result->offerRepair = installed.current && !repair && offerRepairIfCurrent;
        if (result->ok) result->installedPackageSha256 = installed.identity;
        context.log->write(L"[vpx-setup] edition support: " + (installed.ok ? installed.message : installed.error));
        if (!PostMessageW(context.window, kVpxSetupFinishedMessage, 0, reinterpret_cast<LPARAM>(result.get())))
            return;
        result.release();
    });
    return true;
}

void installVpxSupport(AppState *state, bool guided, const std::wstring &localZip,
                       const std::wstring &approvedNewInstall) {
    if (state->vpxSetupRunning.load()) return;
    const std::wstring executable = findVpxExecutable(state);
    if (executable.empty()) {
        state->vpxSetupInline = false;
        guided_setup::prompt(guided, state->window, L"Choose VPinballX_BGFX64.exe from your VPX 10.9.0 installation first.",
                    L"VPX setup", MB_OK | MB_ICONINFORMATION, guided_setup::attention);
        if (guided) {
            state->guidedSetupActive = false;
            cancelPendingAddGame(state);
        }
        return;
    }
    // Recheck the exact destination after the picker. A newly present folder
    // or a different player must go through the normal replacement review.
    const auto pluginDirectory = native::vpxsetup::pluginDirectory(executable);
    const bool confirmed = guided && localZip.empty() && executable == approvedNewInstall &&
        newSupportDestination(pluginDirectory);
    if (installEditionSupport(state, executable, guided, false, false, confirmed)) return;
    std::wstring version;
    kiki::native::visual_pinball_update::installedRevision(
        executable, nullptr, &version);
    const std::wstring shownVersion = version.empty()
        ? L"Visual Pinball 10.9.0"
        : L"Visual Pinball " + version;
    std::ifstream marker(fs::path(pluginDirectory) / L"KIKI_CHANNEL");
    std::string installedChannel;
    if (marker >> installedChannel && installedChannel != kiki::product::edition.channel) {
        const auto message = L"This VPX folder already has another edition of Kiki. Choose a separate VPX "
                             L"installation in the library under Settings > Installations. No files were changed.";
        if (state->vpxSetupInline) SetWindowTextW(state->vpxSetupStatusTarget, message);
        else guided_setup::prompt(guided, state->window, message,
            L"Different Kiki edition installed", MB_OK | MB_ICONWARNING, guided_setup::attention);
        state->vpxSetupInline = false;
        state->guidedSetupActive = false;
        cancelPendingAddGame(state);
        return;
    }
    const auto &feed = state->workbench.updateFeed;
    const bool github = native::runtime_updates::feedFor(feed.empty() ? native::kDefaultUpdateFeed : feed,
                                                          false) == native::runtime_updates::publicFeed;
    const std::wstring source = !localZip.empty()
        ? L"Install the plugin from this ZIP:\r\n" + localZip
        : native::vpx_package_source::hasBundledPackage(feed)
            ? L"Install the VPX plugin included in Gadget."
        : github ? L"Download and verify the Windows plugin ZIP from Kiki releases on GitHub."
                 : L"Download and verify the plugin ZIP from the configured release feed.";
    const std::wstring prompt =
        shownVersion + L" is ready.\r\n" + executable + L"\r\n\r\n" + source +
        L"\r\n\r\nThe ZIP includes the VPX plugin, Kiki runtime, graphics libraries and controller script."
        L"\r\n\r\nInstall to:\r\n" + pluginDirectory +
        L"\r\n\r\nExisting Kiki files may be replaced. Unrecognized files are saved in Kiki-Recovery beside the plugins folder. Your tables and VPX executable stay in place.";
    const int answer = (state->vpxSetupInline || confirmed) ? IDYES : guided_setup::prompt(guided,
        state->window, prompt.c_str(),
        L"Install Kiki support for VPX",
        MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2, guided_setup::support);
    if (answer != IDYES) {
        state->guidedSetupActive = false;
        cancelPendingAddGame(state);
        return;
    }
    state->guidedSetupActive = guided;
    if (state->vpxSetupWorker.joinable()) state->vpxSetupWorker.join();
    setVpxSetupUi(state, true);
    const VpxSetupContext context{state->paths, executable, &state->log,
                                  state->window, state->probe.path};
    const auto channel = kiki::native::vpx_package_source::Channel::Stable;
    state->vpxSetupWorker = std::thread([context, channel, feed, localZip]() {
        auto result = std::make_unique<VpxSetupResult>();
        kiki::native::vpx_package_source::StagedPackage package;
        result->ok = kiki::native::vpx_package_source::stageNewestWindowsPackage(
            context.paths.updateDirectory,
            [&](const std::wstring &message) { vpxSetupStatus(context, message); },
            &package, &result->error, channel, nullptr, kiki::native::wide(KIKI_GADGET_VERSION),
            &result->requiredGadgetVersion, feed, {}, localZip);
        if (result->ok) {
            std::wstring selection =
                L"[vpx-setup] selected base package " +
                package.selected.fileName;
            if (package.selected.revision)
                selection += L" (revision " +
                             std::to_wstring(package.selected.revision) + L")";
            else
                selection += localZip.empty() ? L" (release)" : L" (local ZIP)";
            context.log->write(selection);
        }
        if (result->ok) {
            vpxSetupStatus(context, L"Installing the matched VPX support package...");
            const std::wstring timestamp = backupTimestamp();
            setAsidePreviousRuntime(context);
            result->ok = kiki::native::vpxsetup::publishInitialInstall(
                package.extractedRoot, context.executable,
                timestamp, false, &result->error,
                &result->changedFiles, &result->deferredCleanup);
            if (result->ok)
                result->successMessage = L"Installed " +
                    package.selected.fileName + L" as one matched package.";
        }
        if (result->ok) result->installedPackageSha256=kiki::native::wide(package.sha256);
        kiki::native::vpx_package_source::discard(&package);
        if (!PostMessageW(context.window, kVpxSetupFinishedMessage, 0,
                          reinterpret_cast<LPARAM>(result.get())))
            return;
        result.release();
    });
}

void setAsidePreviousRuntime(const VpxSetupContext &context) {
    native::vpxsetup::cleanDeferredFiles(context.executable, context.paths.configFile);
    if (context.installedRuntime.empty() || !context.log) return;
    kiki::native::previous_runtime::setAside(
        context.paths.dataRoot, context.installedRuntime,
        [&](const std::wstring &message) { context.log->write(message); });
}

}  // namespace kiki::gadget_app
