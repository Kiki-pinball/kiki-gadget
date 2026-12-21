#include "../KikiGadgetOperations.h"
#include "app/GadgetVersionText.h"

namespace kiki::gadget_app {

void updateLatestVpxPackage(AppState *state, bool repair, bool offerRepairIfCurrent) {
    if (!state || state->vpxSetupRunning.load() || state->closeDeadline) return;
    const std::wstring executable = findVpxExecutable(state);
    if (executable.empty()) {
        kiki::native::notice::show(
            state->window,
            L"Visual Pinball 10.9 is required before updating the Kiki plugin. Use Guided Setup to upgrade your installation or choose a VPX 10.9 executable.",
            L"VPX installation is not configured",
            MB_OK | MB_ICONINFORMATION);
        return;
    }
    // An edition with its own package installs and repairs its support from it.
    if (installEditionSupport(state, executable, false, repair, offerRepairIfCurrent)) return;
    if (!kiki::native::vpxsetup::inspect(executable).ready()) {
        // An older ABI is expected during an app upgrade. Offer the matched
        // installer instead of requiring the new runtime before updating it.
        installVpxSupport(state);
        return;
    }

    const auto channel = kiki::native::vpx_package_source::Channel::Stable;
    kiki::native::update::File offeredPackage;
    std::wstring discoveryError;
    if (!kiki::native::vpx_package_source::discoverNewestWindowsPackage(
            &offeredPackage, &discoveryError, channel, nullptr, state->workbench.updateFeed)) {
        kiki::native::notice::show(state->window, discoveryError.c_str(),
                    L"Could not check the VPX support release",
                    MB_OK | MB_ICONERROR);
        return;
    }

    const std::wstring pluginDirectory =
        (fs::path(executable).parent_path() / L"plugins" / L"kiki").wstring();
    const std::wstring packageName = std::wstring(kiki::native::vpx_package_source::channelName(channel)) +
        L" package (" + kiki::native::wide(offeredPackage.sha256.substr(0, 12)) + L")";
    const std::wstring prompt = repair
        ? L"Kiki will reinstall " + packageName +
              L" as a repair of the matched plugin, runtime, graphics, decoder, manifest, and plugin-owned controller loader under:\r\n\r\n" +
              pluginDirectory +
              L"\r\n\r\nExisting package files will be replaced in place. Continue?"
        : L"Kiki will compare " + packageName +
              L" with the installed plugin, runtime, EGL/GLES graphics DLLs, H.264 decoder, manifest, and plugin-owned controller loader under:\r\n\r\n" +
        pluginDirectory +
        L"\r\n\r\nIf the matched package is already installed, no update will run and Kiki will offer a repair instead. Continue?";
    if (kiki::native::notice::show(state->window, prompt.c_str(),
                    repair ? L"Repair Kiki VPX support package"
                           : L"Check Kiki VPX support package",
                    MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
        return;

    if (state->closeDeadline) return;  // the window began closing during the prompt
    if (state->vpxSetupWorker.joinable()) state->vpxSetupWorker.join();
    setVpxSetupUi(state, true);
    const VpxSetupContext context{state->paths, executable, &state->log,
                                  state->window, state->probe.path};
    state->vpxSetupWorker = std::thread([context, repair, channel, offeredPackage, offerRepairIfCurrent]() {
        auto result = std::make_unique<VpxSetupResult>();
        kiki::native::vpx_package_source::StagedPackage package;
        result->ok = kiki::native::vpx_package_source::stageNewestWindowsPackage(
            context.paths.updateDirectory,
            [&](const std::wstring &message) { vpxSetupStatus(context, message); },
            &package, &result->error, channel, &offeredPackage, kiki::native::wide(KIKI_GADGET_VERSION), &result->requiredGadgetVersion);
        if (result->ok && !repair &&
            kiki::native::vpxsetup::installedPackageMatches(
                package.extractedRoot, context.executable)) {
            result->offerRepair = offerRepairIfCurrent;
            result->successMessage = L"The newest matched VPX support package is already installed.";
            vpxSetupStatus(context,
                           L"The newest matched VPX support package is already installed.");
        } else if (result->ok) {
            vpxSetupStatus(
                context,
                repair ? L"Reinstalling the matched VPX support package..."
                       : L"Installing the matched VPX support package...");
            setAsidePreviousRuntime(context);
            result->ok = kiki::native::vpxsetup::publishInitialInstall(
                package.extractedRoot, context.executable,
                backupTimestamp(), repair, &result->error,
                &result->changedFiles, &result->deferredCleanup);
        }
        if (result->ok && !result->offerRepair && result->successMessage.empty()) {
            result->successMessage =
                (repair ? L"Repaired " : L"Installed ") +
                package.selected.fileName +
                L" as one matched plugin, runtime, graphics, decoder, and controller-loader package.";
        }
        if (result->ok) result->installedPackageSha256=kiki::native::wide(offeredPackage.sha256);
        kiki::native::vpx_package_source::discard(&package);
        if (!PostMessageW(context.window, kVpxSetupFinishedMessage, 0,
                          reinterpret_cast<LPARAM>(result.get())))
            return;
        result.release();
    });
}

}  // namespace kiki::gadget_app
