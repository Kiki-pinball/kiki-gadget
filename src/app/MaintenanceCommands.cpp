#include "KikiGadgetOperations.h"
#include "modules/runtime/host/LinkedPlatforms.h"
#include "GameUpdates.h"
#include "GameMaintenancePolicy.h"
#include "PlatformMenuOptions.h"
#include "modules/runtime/packages/SystemPackagesWindow.h"
#include "RadiumViewerCommands.h"
#include "../platform/windows/CentralDataRoot.h"
#include "../platform/windows/DataManagement.h"
#include "../modules/game_library/paths/NearbyFolder.h"
#include "../modules/game_import/stern_download_window/SternDownloadWindow.h"
#include "../modules/diagnostics/logs/LogLocations.h"
#include "../modules/runtime/launch/RomLaunch.h"

namespace kiki::gadget_app {
namespace {

namespace nearby = kiki::native::nearby;

// The VPX installation and the tables folder are each other's best hint.
PathPicker vpxExecutablePickerFor(AppState *state) {
    return vpxExecutablePicker(nearby::folder(
        {findVpxExecutable(state),
         kiki::native::directoryOf(
             state->setupSelections.selectedTablesDirectory)}));
}

PathPicker tablesFolderPickerFor(AppState *state) {
    const std::wstring vpxDirectory =
        kiki::native::directoryOf(findVpxExecutable(state));
    return folderPicker(nearby::folder(
        {state->setupSelections.selectedTablesDirectory,
         vpxDirectory + L"\\Tables", vpxDirectory}));
}

std::wstring environmentValue(const wchar_t *name) {
    std::vector<wchar_t> buffer(32768);
    const DWORD length = GetEnvironmentVariableW(
        name, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (!length || length >= buffer.size()) return {};
    return std::wstring(buffer.data(), length);
}

void requestClearSavedData(AppState *state) {
    namespace data = kiki::native::data_management;
    std::wstring error;
    if (state->runtime->running() || state->remoteSession.running() ||
        state->managedVpxProcess || state->extractionRunning.load() ||
        kiki::native::stern_download_window::sternDownloadInProgress() ||
        state->updateWorkRunning.load() || state->vpxSetupRunning.load()) {
        kiki::native::notice::show(state->window,
            L"Close running games and finish any downloads, updates, or extractions before clearing saved data.",
            L"Saved data is in use", MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (data::otherDataWriterRunning(&error) ||
        !data::validateDataDirectory(state->paths.dataRoot,
                                    kiki::native::centralDataRoot(), &error)) {
        kiki::native::notice::show(state->window, error.c_str(),
            L"Cannot clear saved data", MB_OK | MB_ICONWARNING);
        return;
    }
    const std::wstring message =
        L"Are you sure? This permanently deletes your saved Kiki data, including Insider Connected players, earned achievements, high scores, dashboard settings, logs, and cached assets.\r\n\r\n"
        L"To make a backup, copy the entire folder below somewhere outside it before continuing. Choose No, then Open data folder from the cogwheel to make your copy.\r\n\r\n" +
        state->paths.dataRoot +
        L"\r\n\r\n"
        L"Tables and game files outside this folder will stay in place. Gadget will close and stay closed after clearing your data. If you open it again, it will create a new data folder with fresh settings.\r\n\r\nDelete saved data and close Gadget?";
    if (kiki::native::notice::show(state->window, message.c_str(),
            L"Clear saved data?", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
        return;
    state->clearDataOnExit = true;
    closeMainWindow(state);
    // Closing can be cancelled by another window; cancellation never clears data.
    if (IsWindow(state->window)) state->clearDataOnExit = false;
}

}  // namespace

void handleMaintenanceCommand(AppState *state, int id) {
    if (id == kConvertLegacyLibrary) { convertLegacyLibrary(state); return; }
    if (id == kToggleUpdateNotifications) { setUpdateNotifications(state, !state->workbench.updateNotifications); return; }
    if (id == kToggleTableUpdateNotifications) { toggleSelectedTableUpdateNotifications(state); return; }
    if (id == kMaintainGameUpdates) { showGameUpdates(state); return; }
    HWND window = state->window;
    if (kikiOnlyGameCommand(id) && !selectedTableUsesKiki(state)) return;
    if (id == kTroubleOptions || id == kTroubleKeybindings) {
        showOptions(state, id == kTroubleKeybindings);
        return;
    }
    if (state->runtime->running() && gameSettingLockedDuringRom(id)) {
        kiki::native::notice::show(window, kRunningRomSettingNotice,
            L"ROM is running", MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (id == kMaintainTableType) {
        chooseSelectedTableIntegration(state);
    } else if (id == kMaintainTableAuthoring) {
        showSelectedTableAuthoring(state);
    } else if (id == kMaintainRadiumScenes) {
        openSelectedGameRadiumScenes(state);
    } else if (id == kTroubleOpenData) {
        if (reinterpret_cast<INT_PTR>(ShellExecuteW(window, L"open",
                state->paths.dataRoot.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) <= 32)
            kiki::native::notice::show(window,
                (L"Windows could not open the data folder:\r\n\r\n" + state->paths.dataRoot).c_str(),
                L"Cannot open data folder", MB_OK | MB_ICONERROR);
    } else if (id == kTroubleOpenLog) {
        showLogsMenu(state);
    } else if (id == kTroubleOpenVpxIni) {
        const std::wstring appData = environmentValue(L"APPDATA");
        const std::wstring ini = appData.empty() ? std::wstring() :
            kiki::native::joinPath(appData, L"VPinballX\\10.9\\VPinballX.ini");
        if (ini.empty() || !kiki::native::regularFile(ini))
            kiki::native::notice::show(window,
                (L"VPX has not created its roaming settings file yet. Run VPX and save its settings first.\r\n\r\n" + ini).c_str(),
                L"VPX settings unavailable", MB_OK | MB_ICONINFORMATION);
        else if (reinterpret_cast<INT_PTR>(ShellExecuteW(window, L"open",
                     ini.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) <= 32)
            kiki::native::notice::show(window,
                (L"Windows could not open:\r\n\r\n" + ini).c_str(),
                L"Cannot open VPX settings", MB_OK | MB_ICONERROR);
    } else if (id == kTroubleClearData) {
        requestClearSavedData(state);
    } else if (id == kTroubleRotateDisplay) {
        rotatePlayfieldDisplay(state);
    } else if (id == kTroubleDisplayScaling) {
        changeDisplayScaling(state);
    } else if (id == kMaintainOpenManual) {
        openSelectedGameManual(state);
    } else if (id == kMaintainBackglass) {
        showSelectedGameBackglass(state);
    } else if (id == kMaintainTopper) {
        showSelectedGameTopper(state);
    } else if (id == kMaintainTopperAuto) {
        setSelectedTopperSource(state, L"");
    } else if (id == kMaintainTopperKiki) {
        setSelectedTopperSource(state, L"kiki");
    } else if (id == kMaintainTopperDownloaded) {
        setSelectedTopperSource(state, L"video");
    } else if (id == kMaintainTopperOff) {
        setSelectedTopperSource(state, L"off");
    } else if (id == kMaintainBugs) {
        showSelectedGameBugs(state);
    } else if (id == kMaintainDriveTables) {
        const auto *table = selectedSimpleTable(state);
        if (!table || !showAvailableUpdates(state, table->directory, true)) showSelectedGameDriveTables(state);
    } else if (id == kMaintainRename) {
        renameSelectedDashboardItem(state);
    } else if (id == kMaintainFavorite) {
        toggleSelectedDashboardFavorite(state);
    } else if (id == kMaintainFindArtwork) {
        findArtworkForSelectedDashboardItem(state);
    } else if (id == kMaintainChooseArtwork) {
        chooseArtworkForSelectedDashboardItem(state);
    } else if (id == kMaintainRemoveArtwork) {
        removeArtworkFromSelectedDashboardItem(state);
    } else if (id == kMaintainOpenFolder) {
        openSelectedGameFolder(state);
    } else if (id == kMaintainChooseTable) {
        if (chooseTableFileForSelected(state))
            refreshSimpleSelection(state);
    } else if (id == kMaintainAutomaticTable) {
        restoreAutomaticTableSelection(state);
    } else if (id == kTroubleStorageDefaults) {
        chooseStorageDefaults(state, false);
    } else if (id == kMaintainMoveStorage) {
        moveSelectedTableStorage(state);
    } else if (id == kMaintainChooseRom) {
        if (chooseRomRootForSelected(state))
            refreshSimpleSelection(state);
    } else if (id == kMaintainExtract) {
        beginManualExtractionForSelected(state);
    } else if (id == kMaintainConfigureVpx) {
        configureSelectedStandaloneRootForVpx(state);
    } else if (id == kMaintainRepair) {
        if (ensureSelectedTableConfiguration(state, true)) {
            refreshSimpleTables(state);
            refreshSimpleSelection(state);
        }
    } else if (id == kMaintainDebug) {
        toggleDebugLogs(state);
    } else if (id == kMaintainRuntimeOptions) {
        showGameRuntimeOptionsWindow(state);
    } else if (const auto *extra = platformMenuOption(id);
               extra || id == kMaintainSpike2Serialized || id == kMaintainVideoGstreamer || id == kMaintainVideoDirect) {
        const auto *table = selectedSimpleTable(state);
        if (!table || table->integration != TableIntegration::Kiki) return;
        const auto platform = inspectRootForListing(state, selectedRomRoot(state, *table)).runtime.platform;
        if (extra ? !kiki::native::linked::hasExtraOptions(platform) : platform != "spike2") return;
        namespace launch = kiki::native::rom_launch;
        const bool video = id == kMaintainVideoGstreamer || id == kMaintainVideoDirect;
        const auto option = extra ? extra->option :
            video ? launch::RuntimeOption::Spike2DirectVideo : launch::RuntimeOption::Spike2Serialized;
        const bool enabled = video ? id == kMaintainVideoDirect : !launch::effectiveRuntimeOption(
            state->workbench, gameSelection(state, *table, false), option);
        const auto previous = state->workbench.gameSelections;
        auto *selection = gameSelection(state, *table, true);
        kiki::native::workbench::setRuntimeOverride(
            &selection->runtimeOverrides, option, enabled ? 1 : 0);
        std::wstring error;
        if (!kiki::native::workbench::saveSettings(
                state->paths, state->workbench, &error)) {
            state->workbench.gameSelections = previous;
            kiki::native::notice::show(window, error.c_str(),
                L"Game option was not saved", MB_OK | MB_ICONERROR);
            return;
        }
        state->settings.runtimeOptions = launch::effectiveRuntimeOptions(
            state->workbench, selection);
        if (extra) appendStatus(state, std::wstring(launch::runtimeOptionLabel(option)) +
            (enabled ? L" enabled for this game's next start." : L" disabled for this game's next start."));
        else if (video) appendStatus(state, enabled
            ? L"Direct video (FFmpeg) selected for this game's next start."
            : L"GStreamer video selected for this game's next start.");
        else appendStatus(state, enabled
            ? L"Serialized scheduling enabled for this game's next start (diagnostic). Requires a runtime with Spike 2 serialized scheduling support."
            : L"Concurrent scheduling restored for this game's next start.");
    } else if (id == kMaintainRemove) {
        removeSelectedGameFromLibrary(state);
    } else if (id == IdOpenLibrary) {
        if (state->setupState == SetupReadiness::Checking || state->vpxSetupRunning.load()) return;
        state->openedLibrary = true;
        state->launchpadPage = LaunchpadPage::Games;
        KillTimer(window, kGuidedSetupGlowTimer);
        HWND add = GetDlgItem(window, IdSimpleGuidedSetup);
        SetWindowTextW(add, native::setup_selections::primaryActionLabel(native::setup_selections::PrimaryAction::AddGame));
        SetWindowLongPtrW(add, GWLP_USERDATA, TRUE);
        showLaunchpad(state);
        refreshSimpleSelection(state);
        SetFocus(add);
    } else if (id == IdLibrarySetup || (id == IdSimpleGuidedSetup && !state->libraryAvailable())) {
        runGuidedSetup(state);
    } else if (id == IdSimpleGuidedSetup) {
        if (state->openedLibrary)
            beginAddGame(state);
        else if (findVpxExecutable(state).empty())
            handleMaintenanceCommand(state, kTroubleChangeVpx);
        else
            addGameGuided(state);
    } else if (id == IdSimpleTroubleshooting) {
        showSetupTroubleshootingMenu(state);
    } else if (id == kTroubleChangeVpx) {
        const std::wstring path = choosePath(
            window, false, L"Locate VPinballX_BGFX64.exe",
            vpxExecutablePickerFor(state));
        if (!path.empty()) {
            if (confirmVpxExecutableUsable(state, path)) {
                std::wstring saveError;
                if (!rememberSelectedVpxExecutable(
                        state, path, &saveError))
                    kiki::native::notice::show(window, saveError.c_str(),
                                L"VPX setting was not saved",
                                MB_OK | MB_ICONERROR);
                else {
                    if (vpxSupportReady(path))
                        adoptInstalledVpxRuntime(state, path);
                    refreshVpxStatus(state);
                }
            }
        }
    } else if (id == kTroubleChangeTables) {
        const std::wstring path = choosePath(
            window, true, L"Choose your Visual Pinball Tables folder",
            tablesFolderPickerFor(state));
        if (!path.empty()) {
            std::wstring saveError;
            if (!rememberSelectedTablesDirectory(
                    state, path, &saveError)) {
                kiki::native::notice::show(window, saveError.c_str(),
                            L"Tables setting was not saved",
                            MB_OK | MB_ICONERROR);
                return;
            }
            setControlText(window, IdSimpleTablesRoot, path);
            refreshSimpleTables(state);
        }
    } else if (id == kTroubleChangeRuntime) {
        chooseAndConfigureRuntime(state);
    } else if (id == IdInstallPluginZip) {
        if (!kiki::product::edition.publicUpdates || state->vpxSetupRunning.load()) return;
        if (findVpxExecutable(state).empty()) {
            handleMaintenanceCommand(state, kTroubleChangeVpx);
            if (findVpxExecutable(state).empty()) return;
        }
        const auto zip = choosePath(window, false,
            L"Choose the VPX plugin ZIP saved beside kiki-stable-feed.json",
            PathPicker{{}, L"Kiki VPX plugin", L"*.zip"});
        if (!zip.empty()) installVpxSupport(state, false, zip);
    } else if (id == kTroubleRepairVpx) {
        installVpxSupport(state);
    } else if (id == kTroubleChangeMinimize) {
        changeMinimizePreference(state);
    } else if (id == kTroubleDownloadAccounts) {
        showDownloadAccountsWindow(state);

    } else if (id == kTroubleTableCompanions) {
        changeTableCompanionPreference(state);
    } else if (id == kTroubleRuntimeOptions) {
        showRuntimeOptionsWindow(state);
    } else if (id == IdSimpleTablesBrowse) {
        const std::wstring path = choosePath(
            window, true, L"Choose your Visual Pinball Tables folder",
            tablesFolderPickerFor(state));
        if (!path.empty()) {
            std::wstring saveError;
            if (!rememberSelectedTablesDirectory(
                    state, path, &saveError)) {
                kiki::native::notice::show(window, saveError.c_str(),
                            L"Tables setting was not saved",
                            MB_OK | MB_ICONERROR);
                return;
            }
            setControlText(window, IdSimpleTablesRoot, path);
            refreshSimpleTables(state);
        }
    } else if (id == IdSimpleRefresh) {
        refreshSimpleTables(state);
    } else if (id == IdSimpleRuntimeBrowse) {
        chooseAndConfigureRuntime(state);
    } else if (id == IdSimpleDebugLogs) {
        toggleDebugLogs(state);
    } else if (id == IdSimpleOpenLogs) {
        showLogsMenu(state);
}
}

}  // namespace kiki::gadget_app
