#include "KikiGadgetOperations.h"
#include "app/GadgetVersionText.h"
#include "GadgetEntry.h"
#include "modules/game_import/archive/rar/Rar.h"
#include "modules/launchpad/drive_tables/DriveTablesWindow.h"
#include "modules/vpx/authoring/TableGuidanceWindow.h"
#include "modules/launchpad/backglass/BackglassWindow.h"
#include "../platform/windows/CentralDataRoot.h"
#include "../platform/windows/PortableDirectory.h"
#include "../platform/windows/DataManagement.h"
#include "../platform/windows/SingleInstance.h"
#include "modules/download_accounts/GoogleDriveAccount.h"
#include "modules/diagnostics/performance/PerformanceWorker.h"
#include "modules/runtime/packages/SystemPackagesCommand.h"
#include "modules/updates/sources/RuntimeUpdates.h"
#include "modules/vpx/setup/VpxPackageSource.h"
#include "modules/updates/sources/FeedAccess.h"
#include "core/ProductEdition.h"
#include "EditionUpdate.h"

using namespace kiki::gadget_app;

static int runGadget(HINSTANCE instance, int showCommand, EditionCommand editionCommand,
                     std::wstring *dataToClear, kiki::native::single_instance::Guard &instanceGuard) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    InitCommonControls();
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    std::vector<std::wstring> arguments =
        kiki::native::cli::arguments();
    if (arguments.size() == 2 && arguments[1] == L"--check-release-config") {
        if (!kiki::product::embeddedFeedsAllowed(kiki::product::edition.publicUpdates,
                                                 kiki::native::kDefaultUpdateFeed,
                                                 kiki::native::runtime_updates::hasPrivateFeed())) {
            writeConsole(L"An edition without public updates must not embed an update feed.\r\n", true);
            CoUninitialize();
            return 1;
        }
        const bool library = *kiki::native::google_drive::kGatewayUrl != 0;
        const bool configured = !library || kiki::native::google_drive::embeddedClientConfigured();
        writeConsole(!library ? L"Standalone build without Shared Library.\r\n" :
                     configured ? L"Embedded Google Desktop registration is ready.\r\n"
                                : L"Shared Library requires a Google Desktop registration.\r\n",
                     !configured);
        CoUninitialize();
        return configured ? 0 : 1;
    }
    // Without an update source of its own, the edition update options change
    // nothing at all: no settings, log or folder is created.
    const auto editionUpdateOption = [&](const std::wstring &argument) {
        return argument == L"--check-edition-update" || argument == L"--apply-edition-update" ||
               argument == L"--check-edition-support" || argument == L"--install-edition-support";
    };
    if (std::any_of(arguments.begin(), arguments.end(), editionUpdateOption) &&
        !kiki::edition_update::available()) {
        writeConsole(L"This edition has no update source of its own. Nothing was checked or changed.\r\n", true);
        CoUninitialize();
        return 3;
    }
    int helperExit = 0;
    if (editionCommand && editionCommand(arguments, helperExit)) {
        CoUninitialize();
        return helperExit;
    }
    if (kiki::performance::workerCommand(arguments, &helperExit)) {
        CoUninitialize();
        return helperExit;
    }
    if (runUpdateHelperCommand(arguments, &helperExit)) {
        CoUninitialize();
        return helperExit;
    }
    const bool helpWasRequested =
        std::find(arguments.begin(), arguments.end(), L"--help") !=
            arguments.end() ||
        std::find(arguments.begin(), arguments.end(), L"-h") !=
            arguments.end();
    const bool diagnosticsWereRequested =
        std::find(arguments.begin(), arguments.end(), L"--diagnose") !=
            arguments.end();
    if (helpWasRequested && !diagnosticsWereRequested) {
        writeConsole(L"kiki-gadget " +
                     kiki::native::wide(KIKI_GADGET_VERSION) + L"\r\n" +
                     commandLineUsage());
        CoUninitialize();
        return 0;
    }

    std::wstring error;
    if (kiki::native::single_instance::interactiveLaunch(arguments)) {
        const auto claim = instanceGuard.claim(&error);
        if (claim != kiki::native::single_instance::Claim::Primary) {
            if (claim == kiki::native::single_instance::Claim::Failed)
                kiki::native::notice::show(nullptr, error.c_str(), L"Could not open Gadget", MB_OK | MB_ICONERROR);
            CoUninitialize();
            return claim == kiki::native::single_instance::Claim::Forwarded ? 0 : 1;
        }
    }
    AppState state;
    // The edition update commands may run against another data folder, for
    // example a test copy beside the executable, instead of the installed one.
    std::wstring dataDirectory;
    if (arguments.size() == 4 && arguments[1] == L"--headless-data-dir" && editionUpdateOption(arguments[3])) {
        std::error_code ec;
        if (!std::filesystem::path(arguments[2]).is_absolute() ||
            !std::filesystem::is_directory(arguments[2], ec)) {
            writeConsole(L"Use an existing absolute data directory.\r\n", true);
            CoUninitialize();
            return 2;
        }
        dataDirectory = arguments[2];
        // Only the data folder that startup scans may hold an applied update:
        // its prepared restart would be found nowhere else.
        if (arguments[3] == L"--apply-edition-update" &&
            !kiki::native::isCentralDataReference(std::filesystem::path(dataDirectory), {})) {
            writeConsole(L"--apply-edition-update uses the installed data folder only. Nothing was changed.\r\n", true);
            CoUninitialize();
            return 2;
        }
        arguments.erase(arguments.begin()+1, arguments.begin()+3);
    }
    // A standalone regression run must never read or rewrite installed
    // settings, auto-detect a user's library or queue an update.
    if (arguments.size() >= 3 && arguments[1] == L"--headless-data-dir") {
        const std::filesystem::path data(arguments[2]);
        arguments.erase(arguments.begin()+1, arguments.begin()+3);
        CommandLine run;
        std::error_code ec;
        if (!kiki::native::cli::parse(arguments, &run, &error) || !run.headless ||
            !run.autoStart || !run.runForMilliseconds || run.settings.runtimePath.empty() ||
            !run.updateLink.empty() || !run.extractArguments.empty() ||
            !data.is_absolute() || !std::filesystem::create_directory(data, ec)) {
            writeConsole(L"Use a new absolute data directory with a bounded headless ROM run. " + error + L"\r\n", true);
            CoUninitialize();
            return 2;
        }
        if (!kiki::native::initializePathsInDirectory(&state.paths, data.wstring(), &error) ||
            !state.log.open(state.paths.sessionLog, &error)) {
            writeConsole(error + L"\r\n", true);
            CoUninitialize();
            return 1;
        }
        state.settings = run.settings;
        state.runForMilliseconds = run.runForMilliseconds;
        int status = runHeadless(&state);
        CoUninitialize();
        return status;
    }
    if (!(dataDirectory.empty() ? kiki::native::initializePortablePaths(&state.paths, &error)
                                : kiki::native::initializePathsInDirectory(&state.paths, dataDirectory, &error))) {
        writeConsole(error + L"\r\n", true);
        kiki::native::notice::show(nullptr, error.c_str(), L"Kiki portable startup failed",
                    MB_OK | MB_ICONERROR);
        CoUninitialize();
        return 1;
    }
    kiki::native::rar::configure(state.paths.dataRoot);
    if (!state.log.open(state.paths.sessionLog, &error)) {
        writeConsole(error + L"\r\n", true);
        kiki::native::notice::show(nullptr, error.c_str(), L"Kiki logging failed",
                    MB_OK | MB_ICONERROR);
        CoUninitialize();
        return 1;
    }
    const bool hadSettings = kiki::native::regularFile(state.paths.configFile);
    kiki::native::loadLaunchSettings(state.paths, &state.settings, nullptr);
    kiki::native::workbench::loadSettings(state.paths, &state.workbench, nullptr);
    if (!kiki::native::setup_selections::loadOrMigrateFromLegacySettings(
            state.paths, state.workbench.vpxExecutable,
            state.workbench.tablesRoot, state.settings.runtimePath,
            &state.setupSelections, &error)) {
        state.log.write(L"Shared setup selection load failed: " + error);
        state.setupSelections.selectedVpxExecutable =
            state.workbench.vpxExecutable;
        state.setupSelections.selectedTablesDirectory =
            state.workbench.tablesRoot;
        state.setupSelections.selectedRuntimeLibrary =
            state.settings.runtimePath;
    }
    // A cached runtime belongs to its Gadget release. Keep explicit selections
    // and installed VPX files ahead of the fallback on subsequent launches.
    auto &runtimeSelection = state.setupSelections.selectedRuntimeLibrary;
    const auto cacheRoot = fs::path(state.paths.cacheDirectory) / "bundled-runtime";
    const bool managed = fs::path(runtimeSelection).parent_path().parent_path() == cacheRoot;
    if (managed) runtimeSelection.clear();
    if (runtimeSelection.empty() && kiki::product::edition.publicUpdates) {
        const auto installed = kiki::native::probeRuntime(state.paths, {},
            state.setupSelections.selectedVpxExecutable, false);
        if (!installed.ready) {
            std::wstring issue;
            runtimeSelection = kiki::native::vpx_package_source::bundledRuntime(
                state.paths.cacheDirectory, &issue);
            if (!issue.empty()) state.log.write(issue);
        }
    }
    applySharedSetupSelectionsToLegacyConsumers(&state);
    state.workbench.updateFeed = kiki::native::gadget_update_source::
        migrateRetiredDefaultWhilePreservingCustomSource(
            state.workbench.updateFeed,
            kiki::native::kDefaultUpdateFeed);
    // A feed saved by another build is never used; the next settings save drops it.
    state.workbench.updateFeed =
        kiki::native::feed_access::usable(state.workbench.updateFeed);
    if (!state.setupSelections.tablesDirectoryWasSelected()) {
        std::wstring automaticallySelectedTables;
        const auto candidates = kiki::native::candidateTablesDirectories(state.paths);
        if (!candidates.empty()) automaticallySelectedTables = candidates.front();
        else if (!state.settings.sysrootPath.empty()) {
            fs::path candidate = fs::path(state.settings.sysrootPath);
            for (int level = 0; level < 4 && candidate.has_parent_path(); ++level)
                candidate = candidate.parent_path();
            if (_wcsicmp(candidate.filename().c_str(), L"Tables") == 0 &&
                kiki::native::directoryExists(candidate.wstring()))
                automaticallySelectedTables = candidate.wstring();
        }
        if (!automaticallySelectedTables.empty() &&
            !rememberSelectedTablesDirectory(
                &state, automaticallySelectedTables, &error)) {
            state.log.write(L"Automatically detected Tables folder was not remembered: " +
                            error);
        }
    }
    CommandLine command;
    command.settings = state.settings;
    if (!kiki::native::cli::parse(arguments, &command, &error)) {
        state.log.write(error);
        writeConsole(error + L"\r\n", true);
        CoUninitialize();
        return 2;
    }
    state.settings = command.settings;
    if (command.autoStart && state.settings.gamePath.empty()) {
        const std::vector<kiki::native::DiscoveredGame> games =
            kiki::native::discoverTableGames(state.paths, &state.log);
        if (!games.empty()) {
            const std::wstring runtime =
                state.setupSelections.selectedRuntimeLibrary;
            const std::wstring codec = state.settings.openH264Path;
            state.settings = games.front().settings;
            state.settings.runtimePath = runtime;
            state.settings.openH264Path = codec;
            kiki::native::saveLaunchSettings(state.paths, state.settings, nullptr);
        }
    }

    state.runForMilliseconds = command.runForMilliseconds;
    state.probe = kiki::native::probeRuntime(
        state.paths, state.setupSelections.selectedRuntimeLibrary,
        state.setupSelections.selectedVpxExecutable, /*deepValidate=*/false);
    if (command.help || command.diagnose) {
        std::wstring text = diagnosticText(state);
        text += commandLineUsage();
        writeConsole(text);
        const int result = command.diagnose && !state.probe.ready ? 1 : 0;
        CoUninitialize();
        return result;
    }
    if (command.checkEditionSupport || command.installEditionSupport) {
        const int result = runEditionSupportCommand(&state, command.installEditionSupport);
        CoUninitialize();
        return result;
    }
    if (command.checkEditionUpdate || command.applyEditionUpdate) {
        const int result = runEditionUpdateCommand(&state, command.applyEditionUpdate);
        CoUninitialize();
        return result;
    }
    if (!command.updateLink.empty()) {
        const int result = checkUpdate(&state, command);
        CoUninitialize();
        return result;
    }
    if (!command.extractArguments.empty()) {
        const int result = runExtractorInspection(&state, command);
        CoUninitialize();
        return result;
    }

    state.log.write(L"Executable: " + state.paths.executable);
    state.log.write(L"Runtime probe: " + state.probe.detail);
    if (command.headless) {
        const int result = runHeadless(&state);
        CoUninitialize();
        return result;
    }
    rememberInitialRelease(state, hadSettings);
    state.displayOnly = command.displayOnly;
    const int result = runWindow(instance, &state, command.startMinimized ? SW_SHOWMINNOACTIVE : showCommand,
                                 command.autoStart, command.replayLogPath, instanceGuard);
    kiki::native::backglass::closeBackglassWindow();
    kiki::native::drive_tables::closeDriveTablesWindow();
    kiki::native::table_authoring::closeWindow();
    instanceGuard.detach();
    if (state.clearDataOnExit) *dataToClear = state.paths.dataRoot;
    CoUninitialize();
    return result;
}

int kiki::gadget_app::runApplication(HINSTANCE instance, int showCommand, EditionCommand command) {
    std::wstring dataToClear;
    int result = 0;
    {
        kiki::native::single_instance::Guard instanceGuard;
        result = runGadget(instance, showCommand, command, &dataToClear, instanceGuard);
        // Keep the instance claim until all saved-data cleanup is complete.
        if (!dataToClear.empty()) {
            std::wstring error;
            if (kiki::native::data_management::otherDataWriterRunning(&error) ||
                !kiki::native::data_management::clearDataDirectory(
                    dataToClear, kiki::native::centralDataRoot(), &error)) {
                kiki::native::notice::show(nullptr, error.c_str(),
                    L"Saved data was not completely cleared", MB_OK | MB_ICONERROR);
                return 1;
            }
        }
    }
    return result;
}
