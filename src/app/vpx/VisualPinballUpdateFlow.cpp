#include "../KikiGadgetOperations.h"
#include "../EditionUpdate.h"
#include "../GameUpdates.h"
#include "app/GadgetVersionText.h"
#include "../../platform/windows/DesktopFileOpen.h"
#include "GuidedSetupPages.h"
#include "GuidedSetupNotices.h"

namespace kiki::gadget_app {
namespace {

// "C:\\" on a standard Windows setup; the suggested folder lands there.
std::wstring systemDriveRoot() {
    wchar_t windows[MAX_PATH]{};
    if (!GetSystemWindowsDirectoryW(windows, MAX_PATH)) return L"C:\\";
    const std::wstring root = fs::path(windows).root_path().wstring();
    return root.empty() ? L"C:\\" : root;
}

/* Asks the user to name the folder for a new Visual Pinball installation.
 * The prompt starts with Kiki's suggestion so one click accepts it, and it
 * validates the destination before starting an in-app download.
 * Returns "" when the user cancels. */
std::wstring chooseNewInstallationFolder(
    AppState *state, const kiki::native::drive_artifact::Candidate &offered,
    bool *overwriteConfirmed) {
    using namespace kiki::native::visual_pinball_update;
    guided_setup::VpxFolder page;
    page.version = offered.versionLabel;
    page.browse = [](HWND owner, const std::wstring &current) {
        auto folder = fs::path(current);
        while (folder.has_relative_path() && !native::directoryExists(folder.wstring()))
            folder = folder.parent_path();
        return choosePath(owner, true, L"Choose the Visual Pinball installation folder",
                          folderPicker(folder.wstring()));
    };
    page.downloadLink = [window = state->window, url = offered.fileId] {
        if (FAILED(kiki::native::desktop_file::openUrl(url)))
            native::notice::showSetup(window,
                (L"Windows could not open the Visual Pinball download.\r\n\r\n" + url).c_str(),
                L"Open GitHub download", MB_OK | MB_ICONWARNING, guided_setup::attention);
    };
    page.validate = [offered](HWND owner, const std::wstring &value) {
        const auto problem = newInstallationFolderProblem(value, offered);
        if (problem.empty()) return true;
        native::notice::showSetup(owner, problem.c_str(), L"Check the installation folder",
            MB_OK | MB_ICONINFORMATION, guided_setup::folderProblem);
        return false;
    };
    if (!page.create(state->window, state->workbench.launchpadPalette,
                     proposedInstallationFolder(offered, systemDriveRoot()))) return {};
    page.run(state->window, page.Path);
    const auto &folder = page.result;
    if (folder.empty()) return {};
    *overwriteConfirmed = kiki::native::directoryExists(folder);
    if (*overwriteConfirmed && native::notice::showSetup(
            state->window,
            (L"This folder already exists:\r\n\r\n" + folder +
             L"\r\n\r\nSetup will replace files with matching names, including Visual Pinball and Kiki support files. Other files stay in place. No backup copies are made. Continue?").c_str(),
            L"Use existing Visual Pinball folder?",
            MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2, guided_setup::overwrite) != IDYES)
        return {};
    return folder;
}

}  // namespace

void updateVisualPinball(AppState *state, bool guided, bool newInstallation,
                        const std::wstring &chosenExecutable) {
    if (!state || state->vpxSetupRunning.load() || state->closeDeadline) return;

    const std::wstring currentExecutable = newInstallation ? std::wstring()
        : chosenExecutable.empty() ? state->setupSelections.selectedVpxExecutable : chosenExecutable;
    std::wstring installationRoot;
    if (!newInstallation) {
        std::wstring locationError;
        if (!kiki::native::visual_pinball_update::existingInstallationRoot(
                currentExecutable, &installationRoot, &locationError)) {
            state->log.write(L"[vpx-update] " + locationError);
            guided_setup::prompt(guided,
                state->window, locationError.c_str(),
                L"Visual Pinball location needs attention", MB_OK | MB_ICONWARNING, guided_setup::attention);
            if (guided) {
                state->guidedSetupActive = false;
                cancelPendingAddGame(state);
            }
            return;
        }
    }

    using namespace kiki::native::visual_pinball_update;
    const auto installed = installedVersion(currentExecutable);
    if (guided && isSupportedVersion(installed)) {
        continueGuidedSetupWithCurrentVpx(state);
        return;
    }
    const auto visualPinball = publicHost();
    const auto revisionComparison = compareVersion(installed, visualPinball);
    const bool supportedHost = isSupportedVersion(installed);
    if (!supportedHost && revisionComparison == RevisionComparison::Newer) {
        guided_setup::prompt(guided, state->window, L"This installation is newer than the supported VPX 10.9 series. Choose a separate VPX 10.9 installation.",
                                  L"Visual Pinball 10.9 required", MB_OK | MB_ICONINFORMATION, guided_setup::attention);
        state->guidedSetupActive = false;
        cancelPendingAddGame(state);
        return;
    }
    const bool currentOrNewer =
        revisionComparison ==
            kiki::native::visual_pinball_update::RevisionComparison::Current ||
        revisionComparison ==
            kiki::native::visual_pinball_update::RevisionComparison::Newer;
    if (!guided && currentOrNewer) {
        const bool currentIsExactOfferedBuild =
            revisionComparison == kiki::native::visual_pinball_update::
                                      RevisionComparison::Current;
        const std::wstring message =
            L"Visual Pinball " + std::to_wstring(installed[3]) +
            (currentIsExactOfferedBuild
                 ? L" matches the pinned build. No VPX update is needed."
                 : L" is newer than the pinned build. No VPX update will run.") +
            L"\r\n\r\nCheck the Kiki plugin/runtime package too, and offer a repair if it is already current?";
        if (kiki::native::notice::show(state->window, message.c_str(),
                        L"Visual Pinball is up to date",
                        MB_YESNO | MB_ICONINFORMATION | MB_DEFBUTTON1) == IDYES)
            updateLatestVpxPackage(state);
        return;
    }
    const bool inPlace = !installationRoot.empty();
    std::wstring installationFolder;
    bool overwriteConfirmed = false;
    if (!inPlace) {
        installationFolder = chooseNewInstallationFolder(state, visualPinball, &overwriteConfirmed);
        if (installationFolder.empty()) {
            if (guided) {
                state->guidedSetupActive = false;
                cancelPendingAddGame(state);
            }
            return;
        }
    }

    std::wstring currentVersion;
    std::uint64_t ignoredRevision = 0;
    kiki::native::visual_pinball_update::installedRevision(
        currentExecutable, &ignoredRevision, &currentVersion);
    std::wstring prompt =
        L"This and future Kiki updates require Visual Pinball 10.9. After upgrading from 10.8.1, review your input, display and nudging settings.\r\n\r\n";
    if (!currentExecutable.empty()) {
        prompt += L"Selected: " +
                  (currentVersion.empty() ? L"Unknown version"
                                          : L"VPX " + currentVersion) +
                  L"\r\nGitHub release: VPX " + visualPinball.versionLabel +
                  L"\r\n" + currentExecutable + L"\r\n\r\n";
    }
    const std::wstring destination = inPlace ? installationRoot
                                             : installationFolder;
    prompt += L"Installation folder:\r\n" + destination + L"\r\n\r\n";
    prompt += inPlace
        ? L"Kiki updates Visual Pinball in place and installs the official Kiki plugin and runtime, replacing any local builds. Your tables and settings stay in place. Continue?"
        : L"Kiki installs the supported VPX build into the folder named above and adds the newest matched Kiki plugin/runtime package. Continue?";
    if ((!guided || (inPlace && !supportedHost)) && guided_setup::prompt(guided,
                    state->window, prompt.c_str(),
                    guided ? L"Upgrade Visual Pinball" : L"Check Visual Pinball for updates",
                    MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON1, guided_setup::upgrade) != IDYES) {
        if (guided) {
            state->guidedSetupActive = false;
            cancelPendingAddGame(state);
        }
        return;
    }

    // An edition with its own package installs its support from it after Visual Pinball.
    const bool edition = kiki::edition_update::available();
    if (edition) {
        const auto source = kiki::edition_update::supportSource(
            {fs::path(state->paths.dataRoot), fs::path(state->paths.executable), fs::path(currentExecutable), {}, {}});
        if (!source.problem.empty() || gameUpdateBusy(state)) {
            guided_setup::prompt(guided, state->window,
                (source.problem.empty() ? std::wstring(L"Finish the running game, installation or download first.")
                                        : source.problem).c_str(),
                L"Install Kiki support for VPX", MB_OK | MB_ICONINFORMATION, guided_setup::attention);
            if (guided) {
                state->guidedSetupActive = false;
                cancelPendingAddGame(state);
            }
            return;
        }
    }
    state->log.write(L"[vpx-update] selected executable: " + currentExecutable);
    state->log.write(L"[vpx-update] installation folder: " + destination);
    if (state->closeDeadline) return;  // the window began closing during the prompts
    if (state->vpxSetupWorker.joinable()) state->vpxSetupWorker.join();
    setVpxSetupUi(state, true);
    const VpxSetupContext context{state->paths, currentExecutable,
                                  &state->log, state->window, state->probe.path};
    const auto channel = kiki::native::vpx_package_source::Channel::Stable;
    state->vpxSetupWorker = std::thread(
        [context, installationFolder, installationRoot, visualPinball, inPlace, overwriteConfirmed,
         channel, edition, feed = state->workbench.updateFeed]() {
            auto result = std::make_unique<VpxSetupResult>();
            const auto status = [&](const std::wstring &message) {
                vpxSetupStatus(context, message);
            };
            // The public VPX download is usable even when the signed Kiki feed
            // is unavailable. Only publish files once both packages verify.
            std::wstring archive, supportMessage;
            // The support source is decided completely before anything is downloaded or replaced.
            if (edition) {
                const std::atomic<bool> cancel{false};
                const auto plan = kiki::edition_update::checkSupport(
                    {fs::path(context.paths.dataRoot), fs::path(context.paths.executable), fs::path(context.executable),
                     {}, {}}, cancel);
                if (!plan.ok) {
                    result->error = L"Visual Pinball was not changed. " + plan.error;
                    result->offerUpdateCheck = plan.offerUpdate;
                    if (PostMessageW(context.window, kVpxSetupFinishedMessage, 0, reinterpret_cast<LPARAM>(result.get())))
                        result.release();
                    return;
                }
            }
            result->ok = kiki::native::visual_pinball_update::obtainArchive(
                visualPinball, context.paths.updateDirectory, status, nullptr, &archive, &result->error);
            kiki::native::vpx_package_source::StagedPackage support;
            if (result->ok && !edition) {
                result->ok = kiki::native::vpx_package_source::stageNewestWindowsPackage(
                    context.paths.updateDirectory, status, &support, &result->error, channel, nullptr,
                    kiki::native::wide(KIKI_GADGET_VERSION), &result->requiredGadgetVersion, feed);
                if (!result->ok && result->requiredGadgetVersion.empty())
                    result->error = L"Visual Pinball " + visualPinball.versionLabel +
                        L" was downloaded and verified. Kiki support could not be prepared.\r\n\r\n" +
                        result->error + L"\r\n\r\nNo installation files were changed. "
                        L"Kiki will check and reuse this ZIP when you retry.\r\n" + archive;
            }
            bool createdInstallation = false;
            if (result->ok) {
                if (inPlace) {
                    result->ok = kiki::native::visual_pinball_update::
                        installOverExisting(
                            archive, visualPinball,
                            installationRoot,
                            context.paths.updateDirectory, status, nullptr,
                            &result->installedVpxExecutable, &result->error);
                } else {
                    result->ok = kiki::native::visual_pinball_update::
                        installIntoNewDirectory(
                            archive, visualPinball, installationFolder,
                            status, nullptr,
                            &result->installedVpxExecutable,
                            &createdInstallation, &result->error, overwriteConfirmed);
                }
            }

            if (result->ok && edition) {
                setAsidePreviousRuntime(context);
                const std::atomic<bool> cancel{false};
                auto installed = kiki::edition_update::installSupport(
                    {fs::path(context.paths.dataRoot), fs::path(context.paths.executable),
                     fs::path(result->installedVpxExecutable), {}, {}},
                    false, cancel, [&](const kiki::native::update_progress::Activity &activity) {
                        vpxSetupStatus(context, activity.phase);
                    });
                result->ok = installed.ok;
                result->offerUpdateCheck = installed.offerUpdate;
                if (!installed.ok)
                    result->error = L"Visual Pinball " + visualPinball.versionLabel + L" is installed. Kiki support "
                        L"could not be installed: " + installed.error;
                result->changedFiles = std::move(installed.changedFiles);
                result->deferredCleanup = std::move(installed.deferredCleanup);
                if (installed.ok) result->installedPackageSha256 = installed.identity;
                supportMessage = installed.message;
            } else if (result->ok) {
                vpxSetupStatus(
                    context,
                    L"Installing matched Kiki support into Visual Pinball...");
                setAsidePreviousRuntime(context);
                result->ok = kiki::native::vpxsetup::publishInitialInstall(
                    support.extractedRoot, result->installedVpxExecutable,
                    backupTimestamp(), false, &result->error,
                    &result->changedFiles, &result->deferredCleanup);
            }
            if (!result->ok && createdInstallation) {
                const std::wstring createdDirectory = fs::path(
                    result->installedVpxExecutable).parent_path().wstring();
                kiki::native::zip::removeExtractedTree(createdDirectory);
                result->installedVpxExecutable.clear();
            }
            if (result->ok) {
                std::error_code ignored;
                fs::remove(archive, ignored);
                std::wstring installedVersion = visualPinball.versionLabel;
                std::uint64_t finalRevision = 0;
                kiki::native::visual_pinball_update::installedRevision(
                    result->installedVpxExecutable, &finalRevision,
                    &installedVersion);
                result->successMessage =
                    (supportMessage.empty() ? std::wstring() : supportMessage + L"\r\n\r\n") +
                    L"Visual Pinball " + installedVersion +
                    L" and " + (edition ? std::wstring(L"Kiki support") : support.selected.fileName) +
                    L" are ready. Kiki now uses:\r\n" +
                    result->installedVpxExecutable +
                    (inPlace
                         ? L"\r\n\r\nThe update was copied on top of your existing Visual Pinball folder."
                         : createdInstallation
                               ? L"\r\n\r\nYour previous VPX installation was not changed."
                               : L"");
            }
            kiki::native::vpx_package_source::discard(&support);
            if (!PostMessageW(context.window, kVpxSetupFinishedMessage, 0,
                              reinterpret_cast<LPARAM>(result.get())))
                return;
            result.release();
        });
}

}  // namespace kiki::gadget_app
