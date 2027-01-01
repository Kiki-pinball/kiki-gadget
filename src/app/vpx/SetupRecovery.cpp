#include "../UiStrings.h"
#include "../EditionUpdate.h"
#include "modules/vpx/setup/VpxPackageSource.h"
#include "../KikiGadgetOperations.h"
#include "GuidedSetupPages.h"
#include "GuidedSetupNotices.h"
#include "modules/runtime/packages/SystemDefinitions.h"
#include "platform/windows/PopupMenu.h"
#include "platform/windows/MenuGroups.h"
#include "../../modules/game_library/paths/NearbyFolder.h"

namespace kiki::gadget_app {

namespace nearby = kiki::native::nearby;

void offerRuntimeInstallationRecovery(AppState *state,
                                      const std::wstring &detail) {
    if (!state) return;
    state->log.write(L"[runtime] installation needs attention: " + detail);
    const std::wstring checkedRuntime = !state->probe.path.empty()
        ? state->probe.path
        : state->setupSelections.selectedRuntimeLibrary;
    std::wstring evidence = checkedRuntime.empty()
        ? L"No saved runtime path was available."
        : L"Runtime checked:\r\n" + checkedRuntime;
    if (!detail.empty()) evidence += L"\r\n\r\nReason:\r\n" + detail;
    evidence +=
        L"\r\n\r\nNothing has been replaced. Choose a repair action only if the path and reason above identify an installation problem.";
    const int action = kiki::native::choice::show(
        state->window, L"Runtime installation needs attention",
        L"Kiki needs a complete, matched runtime installation",
        evidence,
        {{1, L"Install or repair VPX support",
          L"Put the plugin, runtime, graphics files, and bundled controller loader in the selected VPX folder"},
         {2, L"Choose another runtime installation",
          L"Select a runtime DLL with libEGL.dll and libGLESv2.dll beside it"}},
        1, dialogTheme(state));
    if (action == 2) {
        chooseAndConfigureRuntime(state);
        return;
    }
    if (action != 1) return;

    std::wstring executable = findVpxExecutable(state);
    if (executable.empty()) {
        executable = choosePath(
            state->window, false,
            L"Locate VPinballX_BGFX64.exe to install Kiki support",
            vpxExecutablePicker(nearby::folder(
                {kiki::native::directoryOf(
                     state->setupSelections.selectedTablesDirectory),
                 state->paths.dataRoot + L"\\runtimes"})));
        if (executable.empty()) return;
        if (!confirmVpxExecutableUsable(state, executable)) return;
        std::wstring saveError;
        if (!rememberSelectedVpxExecutable(state, executable, &saveError)) {
            kiki::native::notice::show(state->window, saveError.c_str(),
                        L"VPX setting was not saved", MB_OK | MB_ICONERROR);
            return;
        }
        refreshVpxStatus(state);
    }
    installVpxSupport(state, false);
}

namespace {

using SetupOffer = guided_setup::Offer;

bool legacyVpxInstallation(const std::wstring &path) {
    const auto version = kiki::native::visual_pinball_update::installedVersion(path);
    return version.size() == 4 && version[0] == 10 && version[1] == 8 && version[2] == 1;
}

SetupOffer offerVpxSetupChoices(AppState *state, const std::wstring &candidate, bool legacy) {
    guided_setup::VpxChoice page;
    const wchar_t *installDetail = nullptr;
    if (!candidate.empty() && !legacy && newSupportDestination(native::vpxsetup::pluginDirectory(candidate))) {
        if (kiki::edition_update::available())
            installDetail = L"Use the included files or Shared Library and refresh game helpers.";
        else if (native::vpx_package_source::hasBundledPackage(state->workbench.updateFeed))
            installDetail = L"Add the included plugin and runtime to plugins\\kiki.";
        else
            installDetail = L"Download the plugin and runtime and add them to plugins\\kiki.";
    }
    if (page.create(state->window, state->workbench.launchpadPalette, candidate, legacy, installDetail))
        page.run(state->window, page.primary);
    return page.result;
}

}  // namespace

bool ensureTablesDirectorySelected(AppState *state) {
    if (!state) return false;
    // The remembered location is where Kiki creates a new game folder; the
    // per-extract folder step can still redirect it. Ask once, only when
    // nothing has been remembered yet.
    if (kiki::native::directoryExists(
            state->setupSelections.selectedTablesDirectory))
        return true;
    const auto candidates =
        kiki::native::candidateTablesDirectories(state->paths);
    const std::wstring vpxDirectory =
        kiki::native::directoryOf(findVpxExecutable(state));
    const std::wstring destination = choosePath(
        state->window, true,
        L"Choose where Kiki should create the new game folder",
        folderPicker(nearby::folder(
            {candidates.empty() ? std::wstring() : candidates.front(),
             vpxDirectory + L"\\Tables", vpxDirectory})));
    if (destination.empty()) return false;
    std::wstring saveError;
    if (!rememberSelectedTablesDirectory(state, destination, &saveError)) {
        kiki::native::notice::show(state->window, saveError.c_str(),
                    L"Location was not saved", MB_OK | MB_ICONERROR);
        return false;
    }
    refreshSimpleTables(state);
    return true;
}

void runGuidedSetup(AppState *state) {
    if (!state || state->vpxSetupRunning.load()) return;
    std::wstring executable;
    bool installWithSelection = false;
    // A VPX executable the user already configured is used without asking;
    // guided setup only offers a candidate it had to discover, so a repeat
    // run does not re-confirm the same installation.
    const std::wstring configured = findVpxExecutable(state);
    const auto &saved = state->setupSelections.selectedVpxExecutable;
    std::wstring current;
    if (!configured.empty()) {
        executable = configured;
    } else {
        const bool legacy = legacyVpxInstallation(saved);
        current = legacy ? saved : discoverVpxExecutableForGuidedSetup(state);
        const auto offer = offerVpxSetupChoices(state, current, legacy);
        installWithSelection = offer == SetupOffer::UseAndInstall;
        if (offer == SetupOffer::Use || installWithSelection) executable = current;
        if (offer == SetupOffer::Install) {
            state->guidedSetupActive = true;
            updateVisualPinball(state, true, true);
            return;
        }
        if (offer == SetupOffer::Cancel) {
            cancelPendingAddGame(state);
            return;
        }
    }
    if (executable.empty())
        executable = choosePath(
            state->window, false,
            L"Choose VPinballX_BGFX64.exe (not a .vpx table)",
            vpxExecutablePicker(nearby::folder(
                {current, kiki::native::directoryOf(
                              state->setupSelections.selectedTablesDirectory)})));
    if (executable.empty()) {
        cancelPendingAddGame(state);
        return;
    }
    if (legacyVpxInstallation(executable)) {
        state->guidedSetupActive = true;
        updateVisualPinball(state, true, false, executable);
        return;
    }
    if (!confirmVpxExecutableUsable(state, executable)) {
        cancelPendingAddGame(state);
        return;
    }

    std::wstring saveError;
    if (!rememberSelectedVpxExecutable(state, executable, &saveError)) {
        native::notice::showSetup(state->window, saveError.c_str(),
                    L"Guided Setup could not save your selections",
                    MB_OK | MB_ICONERROR, guided_setup::attention);
        cancelPendingAddGame(state);
        return;
    }
    state->probe = kiki::native::probeRuntime(state->paths, {}, executable);
    refreshSimpleTables(state);
    refreshVpxStatus(state);
    state->guidedSetupActive = true;
    if (installWithSelection)
        installVpxSupport(state, true, {}, executable);
    else
        updateVisualPinball(state, true);
}

void continueGuidedSetupWithCurrentVpx(AppState *state) {
    if (!state) return;
    const std::wstring executable = findVpxExecutable(state);
    if (executable.empty()) {
        state->guidedSetupActive = false;
        cancelPendingAddGame(state);
        return;
    }
    if (!kiki::native::vpxsetup::guidedSetupRequiresSupportInstallation(
            kiki::native::vpxsetup::inspect(executable))) {
        adoptInstalledVpxRuntime(state, executable);
        refreshVpxStatus(state);
        if (!state->probe.ready) {
            native::notice::showSetup(
                state->window,
                (L"Guided Setup found all required Kiki support files, but the installed runtime did not pass its load check:\r\n\r\n" +
                 state->probe.detail +
                 L"\r\n\r\nUse Setup troubleshooting to choose another runtime or repair VPX support.").c_str(),
                L"Guided Setup needs attention",
                MB_OK | MB_ICONWARNING, guided_setup::attention);
            state->guidedSetupActive = false;
            cancelPendingAddGame(state);
            return;
        }
        appendStatus(state, L"Visual Pinball and Kiki support are ready.");
        state->guidedSetupActive = false;
        continuePendingAddGame(state);
        return;
    }
    installVpxSupport(state, true);
}

void showSetupTroubleshootingMenu(AppState *state) {
    if (!state || !state->window) return;
    HWND button = GetDlgItem(state->window, IdSimpleTroubleshooting);
    RECT anchor{};
    GetWindowRect(button, &anchor);
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    appendUpdateNotificationsMenu(state, menu);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    if (!state->libraryAvailable()) {
        AppendMenuW(menu, MF_STRING, kTroubleStorageDefaults, L"ROM and save folders...");
        AppendMenuW(menu, MF_STRING, kTroubleDownloadAccounts, L"Download accounts...");
        AppendMenuW(menu, MF_STRING, kTroubleOpenLog, ui_text::logs);
        AppendMenuW(menu, MF_STRING, kTroubleOpenData, L"Open data folder");
        AppendMenuW(menu, MF_STRING, kTroubleClearData, L"Clear saved data...");
    } else {
    AppendMenuW(menu, MF_STRING, kTroubleOptions, L"Options...");
    AppendMenuW(menu, MF_STRING, kConvertLegacyLibrary, L"Convert old Spike 2 installations...");
    AppendMenuW(menu, MF_STRING, kTroubleKeybindings, L"Keybindings...");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    if (!state->setupReady()) AppendMenuW(menu, MF_STRING, IdLibrarySetup, L"Guided Setup...");
    AppendMenuW(menu, MF_STRING, kTroubleChangeVpx,
                L"Change VPinballX_BGFX64.exe...");
    AppendMenuW(menu, MF_STRING, kTroubleStorageDefaults, L"ROM and save folders...");
    AppendMenuW(menu, MF_STRING, kTroubleChangeTables,
                L"Change new-game folder location...");
    AppendMenuW(menu, MF_STRING, kTroubleChangeRuntime,
                L"Choose runtime DLL...");
    AppendMenuW(menu, MF_STRING, kTroubleRuntimeOptions,
                L"Runtime options...");
    AppendMenuW(menu, MF_STRING, kTroubleRepairVpx,
                L"Install or repair VPX plugin and runtime...");
    if (kiki::product::edition.publicUpdates)
        AppendMenuW(menu, MF_STRING, IdInstallPluginZip, L"Install plugin from ZIP...");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kTroubleChangeMinimize,
                L"Change minimize behavior...");
    AppendMenuW(menu, MF_STRING, kTroubleDownloadAccounts,
                L"Download accounts...");
    AppendMenuW(menu, MF_STRING, kTroubleTableCompanions,
                ui_text::tableFiles);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kTroubleRotateDisplay,
                L"Rotate a display...");
    AppendMenuW(menu, MF_STRING, kTroubleDisplayScaling,
                L"Change display scaling...");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kTroubleOpenData, L"Open data folder");
    AppendMenuW(menu, MF_STRING, kTroubleOpenLog, ui_text::logs);
    AppendMenuW(menu, MF_STRING, kTroubleOpenVpxIni, L"Open VPX settings (VPinballX.ini)");
    AppendMenuW(menu, MF_STRING, kTroubleClearData, L"Clear saved data...");
    }
    if (state->libraryAvailable()) {
        if (HMENU grouped = CreatePopupMenu()) {
            namespace groups = kiki::native::menu_groups;
            groups::move(menu, grouped, {kTroubleOptions, kTroubleKeybindings, kConvertLegacyLibrary, kSystemPackages});
            AppendMenuW(grouped, MF_SEPARATOR, 0, nullptr);
            groups::group(menu, grouped, L"Displays and windows", {kTroubleDisplayScaling, kTroubleRotateDisplay, kTroubleChangeMinimize});
            groups::group(menu, grouped, L"Installations", {IdLibrarySetup, kTroubleChangeVpx, kTroubleChangeTables, kTroubleStorageDefaults, kTroubleChangeRuntime, kTroubleRepairVpx, IdInstallPluginZip});
            groups::group(menu, grouped, L"Downloads", {kTroubleDownloadAccounts});
            groups::move(menu, grouped, {kTroubleTableCompanions});
            groups::group(menu, grouped, L"Diagnostics", {kTroubleOpenLog, kTroubleOpenData, kTroubleOpenVpxIni, kTroubleRuntimeOptions});
            AppendMenuW(grouped, MF_SEPARATOR, 0, nullptr);
            groups::move(menu, grouped, {kToggleUpdateNotifications});
            AppendMenuW(grouped, MF_SEPARATOR, 0, nullptr);
            groups::move(menu, grouped, {kTroubleClearData});
            DestroyMenu(menu);
            menu = grouped;
        }
    }
    using Popup = kiki::native::PopupMenu;
    const auto icon = [](UINT id) {
        using Icon = Popup::Icon;
        switch (id) {
            case kTroubleOptions: return Icon::Sliders;
            case kTroubleKeybindings: return Icon::Keys;
            case kConvertLegacyLibrary: return Icon::Update;
            case kSystemPackages: return Icon::Package;
            case kTroubleDisplayScaling: return Icon::Display;
            case kTroubleChangeVpx: return Icon::Folder;
            case kTroubleDownloadAccounts: return Icon::Download;
            case kTroubleTableCompanions: return Icon::Files;
            case kTroubleOpenLog: return Icon::Pulse;
            case kTroubleOpenData: return Icon::Folder;
            case kToggleUpdateNotifications: return Icon::Bell;
            case kTroubleClearData: return Icon::Remove;
            default: return Icon::None;
        }
    };
    const int command = Popup(state->window, menu, state->workbench.launchpadPalette, icon).choose({anchor.right, anchor.top}, TPM_RIGHTALIGN | TPM_BOTTOMALIGN);
    if (command)
        PostMessageW(state->window, WM_COMMAND, MAKEWPARAM(command, 0), 0);
}

}  // namespace kiki::gadget_app
