#include "../TableActions.h"
#include "modules/runtime/loading/MachineLibraryNames.h"
#include "../KikiGadgetOperations.h"
#include "../GameUpdates.h"
#include "modules/runtime/packages/GameAccessRepair.h"
#include "modules/runtime/packages/SystemTableSetup.h"
#include "modules/runtime/packages/SystemPackages.h"
#include "modules/runtime/packages/NativeLaunchComponents.h"
#include "modules/runtime/sessions/TableRegistration.h"
#include "modules/runtime/host/SystemRetirement.h"
#include "modules/runtime/sessions/LaunchGate.h"
#include "VpxRuntimeChoice.h"
#include "modules/vpx/saves/SaveSnapshots.h"
#include "modules/vpx/setup/VpxLaunchCommand.h"
#include "modules/vpx/setup/VpmuInstall.h"
#include "../VpmuCommands.h"
#include "../../modules/game_library/paths/NearbyFolder.h"
#include "../../modules/launchpad/backglass/TopperInstall.h"
#include "../../modules/workspace/tooling/PlayfieldBundleResources.h"
#include "../../modules/workspace/tooling/TopperLayoutExport.h"
#include "modules/launchpad/artwork/DndTopperArtwork.h"

#include <filesystem>
#include <map>
#include <memory>
#include <utility>

namespace kiki::gadget_app {
namespace {

std::vector<wchar_t> launchEnvironment(const std::wstring &systemLaunch, bool protectEditorSaves,
                                       const std::wstring &table = {}, const LaunchSettings &edition = {}) {
    kiki::table_actions::Environment values;
    if (auto block = GetEnvironmentStringsW()) {
        for (const wchar_t *p = block; *p; p += wcslen(p) + 1) {
            const std::wstring entry(p);
            const auto equals = entry.find(L'=', 1); // preserve Windows =C: entries
            if (equals != std::wstring::npos) values[entry.substr(0, equals)] = entry.substr(equals + 1);
        }
        FreeEnvironmentStringsW(block);
    }
    kiki::table_actions::environment(values, systemLaunch);
    values[L"KIKI_PROTECT_EDITOR_SAVES"] = protectEditorSaves ? L"1" : L"0";
    // The editor can open other tables in this process. Bind both paths
    // to the selected table and profile and never inherit a previous choice.
    for (const auto key : {L"KIKI_EDITION_TABLE", L"KIKI_EDITION_PROFILE", L"KIKI_EDITION_ROM", L"KIKI_EDITION_STATE"})
        values.erase(key);
    if (systemLaunch.empty() && !edition.gamePath.empty()) {
        values[L"KIKI_EDITION_TABLE"] = table;
        values[L"KIKI_EDITION_PROFILE"] = edition.profileId;
        values[L"KIKI_EDITION_ROM"] = edition.gamePath;
        values[L"KIKI_EDITION_STATE"] = edition.statePath;
    }
    std::vector<wchar_t> result;
    for (const auto &[name, value] : values) {
        const auto entry = name + L"=" + value;
        result.insert(result.end(), entry.begin(), entry.end());
        result.push_back(L'\0');
    }
    result.push_back(L'\0');
    return result;
}

// Older plugins ignore the selection and would open the stock save.
bool editionPluginReady(AppState *state, const std::wstring &vpx, const LaunchSettings &edition) {
    if (edition.gamePath.empty()) return true;
    const auto plugin = native::machine_libraries::pluginPath(fs::path(vpx).parent_path() / L"plugins/kiki");
    HMODULE module = LoadLibraryExW(plugin.c_str(), nullptr, DONT_RESOLVE_DLL_REFERENCES);
    const bool ready = module && GetProcAddress(module, "KikiRomEditionV1");
    if (module) FreeLibrary(module);
    if (!ready) explainTableRetry(state, L"Update the Kiki VPX plugin to use a modified ROM with its own save.");
    return ready;
}

struct LaunchPreparationRequest {
    fs::path dataRoot, tableFile, systemsRoot;
    std::wstring profile;
    bool registered = false, protectedEditor = false;
};

// Empty while the table's registration is still the one the launch began with.
std::wstring registrationProblem(const LaunchPreparationRequest &request, const std::string &revision) {
    namespace launch = kiki::native::table_launch;
    std::wstring profile, error;
    const bool registered = kiki::table_actions::lookup(request.dataRoot, request.tableFile,
        request.protectedEditor, profile, error, revision);
    if (!launch::unchanged(request.registered, request.profile, registered, profile))
        return launch::kRegistrationChanged;
    return registered ? error : std::wstring{};
}

void prepareTableLaunch(AppState *state, LaunchPreparationRequest request,
                       const std::wstring &title,
                       std::function<void(const kiki::native::table_launch::Result &)> completed) {
    if (state->vpxLaunchPreparation.busy() || state->vpxLaunchPreparation.closing()) return;
    request.systemsRoot = fs::path(findVpxExecutable(state)).parent_path() / L"plugins/kiki";
    if (!state->vpxLoading) beginTableLoading(state, title);
    // Revalidate right before the child starts: the registration may have
    // changed while the worker prepared, and the record belongs to the old one.
    state->afterVpxLaunchPreparation = [state, request, proceed = std::move(completed)](const auto &result) {
        auto error = registrationProblem(request, result.registrationRevision);
        if (error.empty()) error = result.error;
        // The result owns its record: on any path that does not start VPX the
        // record goes when the result does.
        if (!error.empty()) {
            explainTableRetry(state, error);
            return;
        }
        // The launch takes the record over once its VPX process exists.
        state->pendingLaunchRecord = result.owner;
        proceed(result);
        state->pendingLaunchRecord.reset();
    };
    state->vpxLoadingProgress.setStatus(L"Preparing game files...", title);
    state->vpxLaunchPreparation.start([request = std::move(request)](const auto &cancel) {
        kiki::native::table_launch::Result result;
        const auto started = GetTickCount64();
        if (request.registered && !cancel.load())
            result.registrationRevision = kiki::table_actions::prepare(request.dataRoot,
                request.systemsRoot, request.tableFile, request.profile, result.record, result.error);
        if (!result.record.empty())
            result.owner = std::make_shared<kiki::native::table_launch::LaunchRecord>(result.record,
                [data = request.dataRoot](const std::filesystem::path &record) {
                    kiki::table_actions::discard(data, record);
                });
        if (cancel.load()) {
            result.owner.reset();
            result.record.clear();
            result.error = L"Game preparation was cancelled.";
        }
        result.elapsedMs = GetTickCount64() - started;
        return result;
    });
    refreshRunInVpxAction(state);
    refreshRomAction(state);
    usePollTimerInterval(state, 50);
}

/* Keeps the lab attachment trying to reach VPX for as long as the launched
 * process is open: a large table takes longer to load its script than any
 * fixed attempt budget allows. The check owns its own duplicate of the
 * process handle because the session thread can outlive the handle the
 * launch keeps for the poll timer. */
kiki::native::remote::Session::FirstAnswerWait whileProcessOpen(HANDLE process) {
    HANDLE duplicate = nullptr;
    if (!DuplicateHandle(GetCurrentProcess(), process, GetCurrentProcess(),
                         &duplicate, SYNCHRONIZE, FALSE, 0))
        return {};
    std::shared_ptr<void> owned(duplicate,
                                [](HANDLE handle) { CloseHandle(handle); });
    return [owned] {
        return WaitForSingleObject(owned.get(), 0) == WAIT_TIMEOUT;
    };
}

/* Chooses what this session's VPX Topper window shows: an installed
 * download wins automatic selection, else the game's Kiki topper — the
 * regenerated live-LED layout (a user-saved layout overrides the embedded
 * one), or the screen-composited image when no LED layout exists ("led" is
 * the retired spelling of "kiki"). Export trouble never blocks the table. */
kiki::native::managed_vpx::TopperHandoff topperHandoffForLaunch(
    AppState *state, const kiki::native::workbench::GameSelection *selection,
    const std::wstring &tableFile, const std::wstring &resolvedProfile,
    bool topperToggleOn) {
    namespace fs = std::filesystem;
    using kiki::native::managed_vpx::TopperHandoff;
    const std::wstring source = selection ? selection->runtime().topperSource : L"";
    if (source == L"off") return TopperHandoff{{}, true, true, true};
    const bool wantsKiki = source == L"kiki" || source == L"led";
    std::wstring installedVideo;
    const bool hasVideo =
        kiki::native::backglass::topperInstalled(tableFile, &installedVideo);
    if (source == L"image" || (source.empty() && !hasVideo &&
        kiki::native::backglass::staticTopperImageInstalled(tableFile))) {
        const auto layout = (fs::path(tableFile).parent_path() / L"kiki" /
                             L"topper" / L"static-image.json").wstring();
        std::wstring error;
        if (kiki::native::backglass::exportStaticTopperImage(tableFile, layout, &error))
            return TopperHandoff{layout, true, false, true};
        state->log.write(L"[launchpad] static topper export failed: " + error);
        return TopperHandoff{{}, true, true, true};
    }
    if (source == L"video" || (source.empty() && hasVideo)) return {};
    if (!kiki::native::artwork::usesKikiTopper(source, topperToggleOn, hasVideo,
            kiki::native::backglass::staticTopperImageInstalled(tableFile))) return {};
    const std::wstring tableDirectory = kiki::native::directoryOf(tableFile);
    if (tableDirectory.empty() || resolvedProfile.empty()) return {};
    const kiki::native::playfield_bundles::OverlayProvider provider(
        &kiki::native::playfield_bundles::applicationProvider(),
        (fs::path(state->paths.dataRoot) / L"playfield-layouts").wstring());
    kiki::native::topper_export::ExportedTopper exported;
    std::wstring exportError;
    if (!kiki::native::topper_export::exportTopperHandoff(
            provider, resolvedProfile,
            (fs::path(tableDirectory) / L"kiki" / L"topper").wstring(),
            &exported, &exportError)) {
        if (!exportError.empty())
            state->log.write(L"[launchpad] topper export failed: " +
                             exportError);
        // No LED layout: explicit Kiki means the image; quiet the video.
        return wantsKiki ? TopperHandoff{{}, hasVideo, false, false}
                         : TopperHandoff{};
    }
    state->log.write(L"[launchpad] topper layout exported to " +
                     exported.layoutPath);
    /* An explicit Kiki choice must also beat a persistently installed
     * download, which otherwise outranks the layout in the plugin. */
    return TopperHandoff{L"kiki\\topper\\topper-layout.json", hasVideo, false};
}

}  // namespace


void finishVpxLaunchPreparation(AppState *state) {
    std::unique_ptr<kiki::native::table_launch::Result> result;
    try { result = state->vpxLaunchPreparation.take(); }
    catch (...) {
        result = std::make_unique<kiki::native::table_launch::Result>();
        result->error = L"Game preparation failed unexpectedly.";
    }
    if (state->vpxLaunchPreparation.closing() && !state->vpxLaunchPreparation.busy()) {
        state->afterVpxLaunchPreparation = {};
        state->vpxLoading = false;
        PostMessageW(state->window, WM_CLOSE, 0, 0);
        return;
    }
    if (!result) return;
    auto completed = std::move(state->afterVpxLaunchPreparation);
    state->afterVpxLaunchPreparation = {};
    if (state->settings.debugLogs)
        state->log.write(L"[table-loading] background preparation elapsed_ms=" + std::to_wstring(result->elapsedMs));
    refreshRunInVpxAction(state);
    refreshRomAction(state);
    if (completed) completed(*result);
}

/* Runs a gallery table action on the preparation worker so the menu thread
 * stays responsive; one preparation runs at a time. */
bool runTableAction(AppState *state, std::function<std::wstring()> task) {
    if (!task || state->vpxLaunchPreparation.busy() || state->vpxLaunchPreparation.closing()) return false;
    state->afterVpxLaunchPreparation = [state](const auto &result) {
        if (!result.error.empty())
            kiki::native::notice::show(state->window, result.error.c_str(), L"Game preparation",
                                       MB_OK | MB_ICONERROR);
        // Linking or unlinking changes availability without changing the selection key.
        refreshSelectedTableAvailability(state, true);
        refreshSimpleSelection(state);
    };
    state->vpxLaunchPreparation.start([task = std::move(task)](const auto &) {
        kiki::native::table_launch::Result result;
        const auto started = GetTickCount64();
        try { result.error = task(); }
        catch (const std::exception &e) { result.error = kiki::native::wide(e.what()); }
        catch (...) { result.error = L"Game preparation failed unexpectedly."; }
        result.elapsedMs = GetTickCount64() - started;
        return result;
    });
    refreshRunInVpxAction(state);
    refreshRomAction(state);
    usePollTimerInterval(state, 50);
    return true;
}

bool chooseTableAction(AppState *state, HWND owner, const std::filesystem::path &player,
                       const std::filesystem::path &table) {
    if (state->closeDeadline) return true;  // closing: start no new work
    if (state->vpxLaunchPreparation.busy() || state->vpxLaunchPreparation.closing()) return false;
    const std::filesystem::path data = state->paths.dataRoot;
    state->afterVpxLaunchPreparation = [state, owner](const auto &result) {
        state->vpxLoadingProgress.close(false);
        HWND parent = IsWindow(owner) ? owner : state->window;
        if (!result.error.empty()) {
            kiki::native::notice::show(parent, result.error.c_str(), L"Game preparation", MB_OK | MB_ICONERROR);
            return;
        }
        if (!result.detail) return;
        const auto choices = std::static_pointer_cast<const kiki::table_actions::Choices>(result.detail);
        auto task = kiki::table_actions::choose(parent, *choices);
        if (task && !runTableAction(state, std::move(task)))
            kiki::native::notice::show(parent, L"Another game is being prepared. Try again when it finishes.",
                                       L"Game preparation", MB_OK | MB_ICONINFORMATION);
    };
    if (!state->vpxLaunchPreparation.start([data, player, table](const auto &cancel) {
            kiki::native::table_launch::Result result;
            const auto started = GetTickCount64();
            try {
                auto offer = kiki::table_actions::choices(data, player, table, cancel);
                if (!cancel.load()) result.detail = std::move(offer);
            } catch (const std::exception &e) {
                if (!cancel.load()) result.error = kiki::native::wide(e.what());
            } catch (...) {
                if (!cancel.load()) result.error = L"Game preparation failed unexpectedly.";
            }
            result.elapsedMs = GetTickCount64() - started;
            return result;
        })) {
        state->afterVpxLaunchPreparation = {};
        return false;
    }
    // Cancel abandons the check: its result is never taken and nothing opens.
    state->vpxLoadingProgress.show(GetModuleHandleW(nullptr), state->window, L"Game preparation",
        state->workbench.launchpadPalette, [state] {
            state->vpxLaunchPreparation.cancel();
            state->afterVpxLaunchPreparation = {};
            state->vpxLoadingProgress.close(false);
            refreshRunInVpxAction(state);
            refreshRomAction(state);
        }, native::progress_popup::OwnerMode::KeepInteractive);
    state->vpxLoadingProgress.setStatus(L"Checking the game files...",
        table.filename().wstring() + L"\r\nThe list of games opens when the check is done.");
    state->vpxLoadingProgress.setIndeterminate(true);
    refreshRunInVpxAction(state);
    refreshRomAction(state);
    usePollTimerInterval(state, 50);
    return true;
}

namespace {
// A process that reads a launch record starts suspended.
DWORD launchCreationFlags(const AppState *state) {
    return CREATE_UNICODE_ENVIRONMENT | (state->pendingLaunchRecord ? CREATE_SUSPENDED : 0);
}

// The suspended process takes its record over (the edition may lease it to
// the process) and only then runs. On failure the process is ended before it
// ran, the record is given up with its owner, and error says why.
// Ends a suspended VPX that must not run. The record may be held by it (the
// lease), so the record goes only once the process is confirmed gone: at once
// when it exits within a short bound, otherwise on a background shutdown
// thread that waits for the exit. The UI thread never waits longer.
void abandonSuspendedLaunch(AppState *state, PROCESS_INFORMATION &process) {
    const bool terminated = TerminateProcess(process.hProcess, 1) != 0;
    const DWORD terminateError = terminated ? 0 : GetLastError();
    const bool gone = WaitForSingleObject(process.hProcess, 2000) == WAIT_OBJECT_0;
    CloseHandle(process.hThread);
    if (gone) {
        CloseHandle(process.hProcess);
        return;  // the pending record goes with its last owner
    }
    state->log.write(L"[vpx] the stopped VPX has not exited yet" +
        (terminated ? std::wstring() : L" (termination failed: " + kiki::native::windowsError(terminateError) + L")") +
        L"; its launch record stays until it has");
    auto record = std::move(state->pendingLaunchRecord);
    state->pendingLaunchRecord.reset();
    kiki::native::system_retirement::retireWork([process = process.hProcess, record]() mutable {
        if (WaitForSingleObject(process, INFINITE) == WAIT_OBJECT_0) record.reset();
        else if (record) record->keep();  // exit never confirmed: never delete what it may hold
        CloseHandle(process);
    });
}

bool startWithLaunchRecord(AppState *state, PROCESS_INFORMATION &process, std::wstring &error) {
    if (state->pendingLaunchRecord) {
        std::wstring why;
        if (!kiki::table_actions::lease(state->pendingLaunchRecord->path(), process.hProcess, why)) {
            abandonSuspendedLaunch(state, process);
            error = L"Kiki could not hand the prepared game to Visual Pinball, so it was not started: " + why;
            return false;
        }
        if (ResumeThread(process.hThread) == DWORD(-1)) {
            // Never leave a suspended VPX holding the lease.
            const auto reason = kiki::native::windowsError(GetLastError());
            abandonSuspendedLaunch(state, process);
            error = L"Visual Pinball could not be started: " + reason;
            return false;
        }
        state->managedVpxLaunchRecord = std::move(state->pendingLaunchRecord);
        state->pendingLaunchRecord.reset();
    }
    CloseHandle(process.hThread);
    return true;
}
}  // namespace

void finishManagedVpxSession(AppState *state) {
    if (!state) return;
    if (state->managedVpxLaunchRecord) {
        // A VPX process still running reads its record on every start and
        // holds its lease; the record goes only once the process has ended.
        if (state->managedVpxProcess && WaitForSingleObject(state->managedVpxProcess, 0) != WAIT_OBJECT_0)
            state->managedVpxLaunchRecord->keep();
        state->managedVpxLaunchRecord.reset();
    }
    state->vpxLoading = false;
    state->vpxLoadingProgress.close(false);
    state->workspaceWindows.releaseSwitches();
    state->remoteSession.stop();
    if (!state->managedVpxLease.tableIni.empty()) {
        std::wstring restoreError;
        if (!kiki::native::managed_vpx::restoreSidecarLease(
                state->managedVpxLease, &restoreError)) {
            state->log.write(L"[managed-vpx] " + restoreError);
            appendStatus(state, restoreError);
        } else {
            state->log.write(L"[managed-vpx] restored " +
                             state->managedVpxLease.tableIni);
        }
        state->managedVpxLease = {};
        refreshSelectedTopperState(state);
    }
    if (state->managedVpxProcess) {
        state->vpsPlays.session = {};
        CloseHandle(state->managedVpxProcess);
        state->managedVpxProcess = nullptr;
    }
}

void launchSelectedTableDirectly(AppState *state) {
    if (!state || state->romStart.busy() || (state->vpxSaveSnapshot.busy() || state->vpxLaunchPreparation.busy())) return;
    if (state->managedVpxProcess || state->vpxLoading) {
        kiki::native::notice::show(state->window,
            L"Close the current Visual Pinball session before starting another table.",
            L"Visual Pinball is in use", MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (refuseLaunchForSystemGame(state)) return;
    // Finish any state writer already in flight; its success is not a gate.
    if (waitForSelectedGamePreparation(state, [state] { launchSelectedTableDirectly(state); })) return;
    const auto *table = selectedSimpleTable(state);
    if (!table) return;
    const auto tableFile = selectedTableFile(state, *table);
    const auto executable = findVpxExecutable(state);
    if (!kiki::native::regularFile(tableFile) || !kiki::native::regularFile(executable)) {
        kiki::native::notice::show(state->window,
            L"Select an existing VPX table and Visual Pinball executable first.",
            L"Direct launch is unavailable", MB_OK | MB_ICONINFORMATION);
        return;
    }
    const bool protectedEditor = state->workbench.vpxEditorLaunch && state->workbench.protectEditorRomSaves;
    std::wstring registeredProfile, registrationError;
    const bool registered = kiki::table_actions::lookup(state->paths.dataRoot, tableFile, protectedEditor,
        registeredProfile, registrationError);
    if (registered && !registrationError.empty()) {
        kiki::native::notice::show(state->window, registrationError.c_str(),
            L"Direct launch is unavailable", MB_OK | MB_ICONWARNING);
        return;
    }
    const auto edition = registered ? LaunchSettings{} : selectedVpxLaunchPaths(state, *table);
    if (!editionPluginReady(state, executable, edition)) return;
    if (table->integration == TableIntegration::Kiki &&
        kiki::native::save_snapshots::supported(selectedTableProfileId(state,*table))) {
        std::wstring error;
        if (!kiki::native::save_snapshots::directLaunchAllowed(edition.statePath, &error)) {
            kiki::native::notice::show(state->window, error.c_str(),
                L"Save recovery needs attention", MB_OK | MB_ICONWARNING);
            return;
        }
    }
    auto profile = registered ? registeredProfile : selectedTableProfileId(state, *table);
    LaunchPreparationRequest request;
    request.dataRoot = state->paths.dataRoot;
    request.tableFile = tableFile;
    request.profile = profile;
    request.registered = registered;
    request.protectedEditor = protectedEditor;
    prepareTableLaunch(state, std::move(request), table->title,
        [state, tableFile, executable, profile, title = table->title, edition,
         editorLaunch = state->workbench.vpxEditorLaunch, protectedEditor](const auto &prepared) {
        const auto &systemLaunch = prepared.record;
        if (!systemLaunch.empty()) state->log.write(L"[native-adapters] direct launch record: " + systemLaunch.wstring());
        auto environment = launchEnvironment(systemLaunch.wstring(), protectedEditor, tableFile, edition);
        auto command = kiki::native::vpxsetup::vpxLaunchCommandLine(
            executable, tableFile, editorLaunch);
        STARTUPINFOW startup{}; startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};
        const auto working = kiki::native::directoryOf(executable);
        std::wstring error;
        if (!CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr,
                FALSE, launchCreationFlags(state), environment.data(), working.c_str(), &startup, &process))
            error = L"Could not launch VPX: " + kiki::native::windowsError(GetLastError());
        else if (!startWithLaunchRecord(state, process, error))
            state->log.write(L"[vpx] " + error);
        if (!error.empty()) {
            state->vpxLoading = false;
            state->vpxLoadingProgress.close(false);
            kiki::native::notice::show(state->window, error.c_str(), L"VPX did not start", MB_OK | MB_ICONERROR);
            return;
        }
        state->managedVpxProcess = process.hProcess;
        state->vpsPlays.session.begin(tableFile, editorLaunch, false, GetTickCount64());
        state->log.write(L"[vpx] direct launch without Gadget session features: " + tableFile);
        appendStatus(state, L"Opened directly in VPX without a Gadget save backup: " + title);
        state->vpxLoading = false;
        state->vpxLoadingProgress.close(false);
        usePollTimerIntervalAppropriateForVisibleWork(state);
    });
}

namespace {
void launchPreparedTableWithComponents(AppState *state, const kiki::native::TableEntry &tableCopy,
                         const std::wstring &tableFile, const std::wstring &vpx,
                         bool editorLaunch, const std::wstring &resolvedProfile,
                         const fs::path &systemLaunch, bool toolkit) {
    const auto *table = &tableCopy;
    const auto edition = systemLaunch.empty() ? selectedVpxLaunchPaths(state, *table) : LaunchSettings{};
    if (!editionPluginReady(state, vpx, edition)) return;
    if (editorLaunch) {
        state->vpxLoading = false;
        state->vpxLoadingProgress.close(false);
    } else {
        state->vpxLoadingStarted = GetTickCount64();
        state->vpxLoadingProgress.setStatus(L"Loading Visual Pinball...", tableCopy.title);
    }
    std::wstring preparationError;
    const bool nativeTable = !systemLaunch.empty();
    const bool nativeWithoutToolkit = nativeTable && !toolkit;
    const std::wstring tableIni =
        kiki::native::managed_vpx::existingTableSidecar(tableFile);
    const auto platform = inspectRootForListing(state, selectedRomRoot(state, *table)).runtime.platform;
    // The plugin owns platform selection. Never copy an old workbench override
    // into a table INI or opt the user into a CPU trial.
    if (nativeTable) state->log.write(L"[native-adapters] launch record: " + systemLaunch.wstring());
    std::uint16_t port = 0;
    if (!tableIni.empty()) {
        const auto *selection = gameSelection(state, *table, false);
        const kiki::native::managed_vpx::TopperHandoff topper =
            topperHandoffForLaunch(
                state, selection, tableFile, resolvedProfile,
                kiki::native::rom_launch::effectiveRuntimeOption(
                    state->workbench, selection,
                    kiki::native::rom_launch::RuntimeOption::Topper));
        if (!nativeWithoutToolkit) port = kiki::native::managed_vpx::chooseAvailableLoopbackPort(
            &preparationError);
        if ((!nativeWithoutToolkit && !port) || !kiki::native::managed_vpx::prepareSidecarLease(
                         state->paths, tableIni, port,
                         &state->managedVpxLease, &preparationError, topper, nativeWithoutToolkit,
                         !nativeTable ?
                             (kiki::native::workbench::gameShowsStartupMessages(selection, platform) ? 1 : 0) : -1)) {
            state->managedVpxLease = {};
            explainTableRetry(state, L"Kiki could not prepare the table's managed settings: " + preparationError);
            return;
        }
    } else if (!nativeWithoutToolkit) {
        explainTableRetry(state, L"The table's INI file became unavailable while preparing the launch.");
        return;
    }
    std::wstring command = kiki::native::vpxsetup::vpxLaunchCommandLine(
        vpx, tableFile, editorLaunch);
    std::vector<wchar_t> mutableCommand(command.begin(), command.end());
    mutableCommand.push_back(L'\0');
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    const std::wstring working = kiki::native::directoryOf(vpx);
    kiki::native::rom_launch::RuntimeOptionsEnvironment runtimeEnvironment;
    // A Spike 1 table gets no Insider Connected: the runtime inside VPX
    // would refuse to start with it, so launch without it and say so.
    std::vector<kiki::native::rom_launch::RuntimeOption> droppedOptions;
    const std::wstring runtimeOptions =
        kiki::native::rom_launch::runtimeOptionsForPlatform(
            kiki::native::rom_launch::effectiveVpxRuntimeOptions(
                state->workbench, gameSelection(state, *table, false)),
            inspectRootForListing(state, selectedRomRoot(state, *table))
                .runtime.platform,
            &droppedOptions);
    for (kiki::native::rom_launch::RuntimeOption option : droppedOptions)
        state->log.write(
            L"[launchpad] " +
            std::wstring(kiki::native::rom_launch::runtimeOptionLabel(option)) +
            L" is not available on this platform; launching without it");
    kiki::native::rom_launch::applyRuntimeOptionsEnvironment(runtimeOptions, &runtimeEnvironment);
    DWORD launchError = 0;
    auto childEnvironment = launchEnvironment(systemLaunch.wstring(), editorLaunch && state->workbench.protectEditorRomSaves,
                                              tableFile, edition);
    const BOOL created = CreateProcessW(
        vpx.c_str(), mutableCommand.data(), nullptr, nullptr, FALSE, launchCreationFlags(state), childEnvironment.data(),
        working.c_str(), &startup, &process);
    if (!created && !launchError) launchError = GetLastError();
    kiki::native::rom_launch::restoreRuntimeOptionsEnvironment(
        &runtimeEnvironment);
    if (!created) {
        const std::wstring error = L"Could not launch VPinballX_BGFX64.exe: " +
            kiki::native::windowsError(launchError);
        state->log.write(L"[launchpad] " + error);
        finishManagedVpxSession(state);
        explainTableRetry(state, error);
        return;
    }
    if (std::wstring error; !startWithLaunchRecord(state, process, error)) {
        state->log.write(L"[launchpad] " + error);
        finishManagedVpxSession(state);
        explainTableRetry(state, error);
        return;
    }
    state->managedVpxProcess = process.hProcess;
    state->vpsPlays.session.begin(tableFile, editorLaunch, port != 0, GetTickCount64());
    if (nativeWithoutToolkit) {
        // This host has no toolkit connection to acknowledge readiness. Keep
        // process/INI recovery ownership, but do not wait forever for that peer.
        state->vpxLoading = false;
        state->vpxLoadingProgress.close(false);
        appendStatus(state, L"Started native table in Visual Pinball; live tools are unavailable.");
    }
    /* Both engines expose the active-session IC connection. The peer's
     * advertised capabilities determine which other tools are available. */
    if (port &&
        !state->remoteSession.start(&state->log, &preparationError, port,
                                    whileProcessOpen(process.hProcess))) {
        state->log.write(L"[managed-vpx] attachment failed: " +
                         preparationError);
        appendStatus(state, L"VPX started without lab attachment: " +
                                preparationError);
        explainTableRetry(state, L"Visual Pinball started, but Gadget could not monitor the table: " +
            preparationError + L". Close that VPX session before retrying.");
    }
    state->log.write(
        L"[launchpad] launched " + tableFile + L" with " + vpx +
        (editorLaunch ? L" in the editor" : L"") +
        (port ? L" on managed loopback port " + std::to_wstring(port)
              : L" without managed lab attachment"));
    if (port) state->workspaceWindows.showPinnedPaletteForVpxSession();
    notifyGameLaunch(state, resolvedProfile);
    usePollTimerIntervalAppropriateForVisibleWork(state);
}
void launchPreparedTable(AppState *state, const kiki::native::TableEntry &table,
                         const std::wstring &tableFile, const std::wstring &vpx,
                         bool editorLaunch, const std::wstring &profile, bool registered = false) {
    LaunchPreparationRequest request;
    request.dataRoot = state->paths.dataRoot;
    request.tableFile = tableFile;
    request.profile = profile;
    request.registered = registered;
    request.protectedEditor = editorLaunch && state->workbench.protectEditorRomSaves;
    prepareTableLaunch(state, std::move(request), table.title,
        [state, table, tableFile, vpx, editorLaunch, profile](const auto &result) {
            launchPreparedTableWithComponents(state, table, tableFile, vpx, editorLaunch, profile, result.record, result.toolkit);
        });
}
} // namespace

bool refuseLaunchForSystemGame(AppState *state) {
    namespace gate = kiki::native::launch_gate;
    namespace retirement = kiki::native::system_retirement;
    // Read now, not from the copy the poll keeps: a shutdown may have just
    // finished, cleanly or not.
    if (state->afterRomStop) return true;
    const auto retiring = retirement::snapshot();
    // Ownership, not running(): a faulted session still holds its saves until retired.
    switch (gate::decide(gate::observe(state->runtime->hostsSystem(), retiring.pending,
                                       retiring.failures, state->closeDeadline != 0, state->teardownFailed))) {
    case gate::Decision::Proceed:
        return false;
    case gate::Decision::StopAndRefuse:
        // The game holds its saves until it has stopped, on its own thread.
        stopRuntime(state);
        appendStatus(state, L"Stopping the running game. Start the table again when it has stopped.");
        return true;
    case gate::Decision::Refuse:
        if (state->closeDeadline) return true;
        if (state->teardownFailed || retiring.failures) {
            // Told once; the next request goes ahead.
            for (const auto &failure : retirement::takeFailures()) {
                state->log.write(L"[system] " + failure);
                appendStatus(state, L"The game did not shut down cleanly: " + failure);
            }
            state->teardownFailed = false;
            appendStatus(state, L"The last game did not shut down cleanly (see the log). Start the table again to continue.");
        } else {
            appendStatus(state, L"The game is still stopping. Start the table again when it has stopped.");
        }
        return true;
    }
    return true;
}

void launchSelectedTable(AppState *state) {
    if (!state || state->romStart.busy() || (state->vpxSaveSnapshot.busy() || state->vpxLaunchPreparation.busy())) return;
    if (refuseLaunchForSystemGame(state)) return;
    if (state->managedVpxProcess || state->vpxLoading) {
        kiki::native::notice::show(state->window,
            L"A Visual Pinball session is already open. Close it before starting another table.",
            L"Visual Pinball is in use", MB_OK | MB_ICONINFORMATION);
        return;
    }
    const auto *table = selectedSimpleTable(state);
    if (!table) {
        kiki::native::notice::show(state->window,
                    L"Choose a game first.", L"No game selected",
                    MB_OK | MB_ICONINFORMATION);
        return;
    }
    std::wstring tableFile = selectedTableFile(state, *table);
    if (tableFile.empty()) {
        if (chooseTableFileForSelected(state)) launchSelectedTable(state);
        return;
    }
    // A registered table never takes the editor bypass or ordinary discovery.
    namespace launch = kiki::native::table_launch;
    std::wstring registeredProfile, registrationError;
    const bool protectedEditor = state->workbench.vpxEditorLaunch && state->workbench.protectEditorRomSaves;
    const bool registered = kiki::table_actions::lookup(state->paths.dataRoot, tableFile,
        protectedEditor, registeredProfile, registrationError);
    const auto registration = launch::classify(registered, registrationError.empty());
    if (registration != launch::Registration::Unregistered && protectedEditor) {
        if (registrationError.empty()) registrationError = L"Protected editor launches are unavailable for this game.";
        kiki::native::notice::show(state->window, registrationError.c_str(), L"Editor launch blocked", MB_OK | MB_ICONWARNING);
        return;
    }
    if (registration == launch::Registration::Invalid) { explainTableRetry(state, registrationError); return; }
    if (registration == launch::Registration::Valid) {
        const auto executable = findVpxExecutable(state);
        if (!kiki::native::regularFile(executable)) {
            explainTableRetry(state, L"Select a matching VPX installation in Setup.");
            return;
        }
        if (waitForRomStop(state, [state] { launchSelectedTable(state); })) return;
        launchPreparedTable(state, *table, tableFile, executable,
                            state->workbench.vpxEditorLaunch, registeredProfile, true);
        return;
    }
    if (kiki::native::game_readiness::editorBypassAvailable(
            state->workbench.vpxEditorLaunch,
            kiki::native::regularFile(tableFile), selectedVpxReady(state) &&
            table->integration != TableIntegration::Unknown &&
            (table->integration != TableIntegration::Kiki ||
             !kiki::native::managed_vpx::existingTableSidecar(tableFile).empty()))) {
        // Opening an unready table is an authoring escape hatch. Leave its
        // identity, ROM, sidecar and Kiki session untouched until it becomes
        // a normal managed launch.
        const std::wstring executable = table->integration == TableIntegration::Vpmu
            ? vpmuPlayer(state) : findVpxExecutable(state);
        if (!kiki::native::regularFile(executable)) {
            kiki::native::notice::show(
                state->window,
                table->integration == TableIntegration::Vpmu
                    ? L"Choose a Visual Pinball player in VPMU setup." : L"Choose your VPX 10.9.0 executable in Setup.",
                L"Visual Pinball is unavailable", MB_OK | MB_ICONWARNING);
            return;
        }
        std::wstring command = kiki::native::vpxsetup::vpxLaunchCommandLine(
            executable, tableFile, true, table->integration == TableIntegration::Vpmu
                ? native::vpmu_setup::launchOptions(executable) : std::wstring());
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};
        const std::wstring working = kiki::native::directoryOf(executable);
        auto environment = launchEnvironment(L"", state->workbench.protectEditorRomSaves);
        if (!CreateProcessW(executable.c_str(), command.data(), nullptr,
                            nullptr, FALSE, CREATE_UNICODE_ENVIRONMENT, environment.data(), working.c_str(),
                            &startup, &process)) {
            const std::wstring error = L"Could not launch VPX: " +
                kiki::native::windowsError(GetLastError());
            kiki::native::notice::show(state->window, error.c_str(),
                L"VPX did not start", MB_OK | MB_ICONERROR);
            return;
        }
        CloseHandle(process.hThread);
        state->managedVpxProcess = process.hProcess;
        state->log.write(L"[vpx] opened unready table in the plain editor " +
                         tableFile + L" with " + executable);
        appendStatus(state,
            L"Opened in the VPX editor without Kiki setup (press F5 to play): " +
            table->title);
        usePollTimerIntervalAppropriateForVisibleWork(state);
        return;
    }
    beginTableIntegrationScan(state);
    if (table->integration == TableIntegration::Unknown) {
        chooseSelectedTableIntegration(state);
        return;
    }
    if (native::table_script::runsInVpx(table->integration)) {
        const auto executable = table->integration == TableIntegration::Vpmu
            ? vpmuPlayer(state) : findVpxExecutable(state);
        if (!kiki::native::regularFile(executable)) {
            kiki::native::notice::show(state->window, table->integration == TableIntegration::Vpmu
                    ? L"Choose a Visual Pinball player in VPMU setup." : L"Choose your VPX 10.9.0 executable in Setup.",
                L"Visual Pinball is unavailable", MB_OK | MB_ICONWARNING);
            return;
        }
        const bool editorLaunch = state->workbench.vpxEditorLaunch;
        if (!editorLaunch && table->integration == TableIntegration::Vpmu) {
            const auto sidecar = native::managed_vpx::existingTableSidecar(tableFile);
            bool disabled = false;
            const auto advice = native::vpmu_setup::pluginAdvice(executable, vpmuSettings(executable),
                                                                 sidecar, &disabled);
            if (disabled) {
                if (native::notice::show(state->window,
                        L"Enable the installed VPMU plugin for this table and play?\r\n\r\n"
                        L"Gadget will save the setting in the table's INI. Global VPX settings stay unchanged.",
                        L"Enable VPMU", MB_YESNO | MB_ICONQUESTION) != IDYES) return;
                std::wstring error;
                if (!native::vpmu_setup::enableForTable(tableFile, sidecar, &error)) {
                    native::notice::show(state->window, error.c_str(), L"VPMU setup", MB_OK | MB_ICONWARNING);
                    return;
                }
            } else if (!advice.empty()) appendStatus(state, L"VPMU setup: " + advice);
        }
        std::wstring command = kiki::native::vpxsetup::vpxLaunchCommandLine(
            executable, tableFile, editorLaunch, table->integration == TableIntegration::Vpmu
                ? native::vpmu_setup::launchOptions(executable) : std::wstring());
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};
        const auto working = kiki::native::directoryOf(executable);
        auto environment = launchEnvironment(L"", editorLaunch && state->workbench.protectEditorRomSaves);
        if (!CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr,
                FALSE, CREATE_UNICODE_ENVIRONMENT, environment.data(), working.c_str(), &startup, &process)) {
            const auto error = L"Could not launch VPX: " + kiki::native::windowsError(GetLastError());
            if (!state->managedVpxLease.tableIni.empty()) finishManagedVpxSession(state);
            kiki::native::notice::show(state->window, error.c_str(), L"VPX did not start", MB_OK | MB_ICONERROR);
            return;
        }
        CloseHandle(process.hThread);
        state->managedVpxProcess = process.hProcess;
        state->vpsPlays.session.begin(tableFile, editorLaunch, false, GetTickCount64());
        state->log.write(L"[vpx] launched ordinary table " + tableFile +
                         L" with " + executable +
                         (editorLaunch ? L" in the editor" : L""));
        appendStatus(state, editorLaunch
            ? L"Opened in the VPX editor (press F5 to play): " + table->title
            : L"Opened in VPX: " + table->title);
        usePollTimerIntervalAppropriateForVisibleWork(state);
        return;
    }
    saveSimpleRomOptions(state);
    if (kiki::native::managed_vpx::existingTableSidecar(tableFile).empty()) {
        if (!selectedRomReady(state)) {
            setupSelectedGame(state);
            appendStatus(state, L"Table launch paused for game setup. Complete setup, then choose Play again.");
            return;
        }
        if (offerTableSidecar(state, tableFile)) {
            refreshSimpleSelection(state);
            launchSelectedTable(state);
        }
        return;
    }
    if (!confirmSharedSettingsBeforeLaunch(state, tableFile)) return;
    std::wstring vpx = findVpxExecutable(state);
    if (vpx.empty()) {
        const std::wstring selected = choosePath(
            state->window, false, L"Locate VPinballX_BGFX64.exe",
            vpxExecutablePicker(kiki::native::nearby::folder(
                {vpx, kiki::native::directoryOf(
                          state->setupSelections.selectedTablesDirectory)})));
        if (selected.empty()) return;
        if (!confirmVpxExecutableUsable(state, selected)) return;
        std::wstring saveError;
        if (!rememberSelectedVpxExecutable(state, selected, &saveError)) {
            state->log.write(L"[launchpad] VPX selection was not saved: " +
                             saveError);
            appendStatus(state, L"VPX setting was not saved: " + saveError);
        }
        vpx = selected;
        if (vpxSupportReady(vpx)) adoptInstalledVpxRuntime(state, vpx);
    }
    if (waitForSelectedGamePreparation(state, [state] { launchSelectedTable(state); })) return;
    const bool editorLaunch = state->workbench.vpxEditorLaunch;
    if (!prepareNodeLcdBank(state, selectedTableProfileId(state, *table), tableFile, NodeLcdSetup::Table,
        [state] { launchSelectedTable(state); })) return;
    if(editorLaunch && state->workbench.protectEditorRomSaves) {
        const auto plugin=kiki::native::machine_libraries::pluginPath(
            std::filesystem::path(vpx).parent_path()/L"plugins/kiki");
        HMODULE module=LoadLibraryExW(plugin.c_str(),nullptr,DONT_RESOLVE_DLL_REFERENCES);
        const bool supported=module && GetProcAddress(module,"KikiScorePolicyV1");
        if(module)FreeLibrary(module);
        if(!supported) {
            explainTableRetry(state,L"Protected editor saves require the updated Kiki VPX plugin. Update it before launching, or turn protection off in Options > Files & downloads.");
            return;
        }
    }
    if (!ensureRomSetForLaunch(state, selectedRomRoot(state, *table))) return;
    /* The editor shows progress only during save preparation. Once VPX opens,
     * the author decides when to press F5; attachment waits for that process. */
    if (editorLaunch)
        appendStatus(state, L"Opening " + table->title +
            L" in the VPX editor. Press F5 to play; D opens the debug window.");
    beginTableLoading(state, table->title);
    const std::wstring resolvedProfile = selectedTableProfileId(state, *table);
    const std::wstring vpxState = selectedVpxLaunchPaths(state, *table).statePath;
    if (!vpxState.empty()) {
        state->settings.statePath = vpxState;
        state->settings.profileId = resolvedProfile;
        kiki::native::saveLaunchSettings(state->paths, state->settings,
                                         nullptr);
    }
    const auto launchPrepared = [state, tableCopy = *table, tableFile, vpx, editorLaunch, resolvedProfile] {
        launchPreparedTable(state, tableCopy, tableFile, vpx, editorLaunch, resolvedProfile);
    };
    if (prepareVpxSaveSnapshot(state, *table, launchPrepared)) launchPrepared();
}

}  // namespace kiki::gadget_app
