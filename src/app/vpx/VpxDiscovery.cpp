#include "../KikiGadgetOperations.h"
#include "modules/runtime/loading/MachineLibraryNames.h"
#include "modules/runtime/packages/SystemDefinitionLoader.h"

namespace kiki::gadget_app {

bool confirmVpxExecutableUsable(AppState *state,
                                const std::wstring &executable) {
    if (kiki::native::visual_pinball_update::installedRevision(executable, nullptr)) return true;
    const std::wstring prompt =
        kiki::native::visual_pinball_update::installationVersionProblem(executable);
    kiki::native::notice::show(state ? state->window : nullptr, prompt.c_str(),
                               L"Check Visual Pinball", MB_OK | MB_ICONWARNING);
    return false;
}

std::wstring findVpxExecutable(AppState *state) {
    if (!state) return {};
    for (const std::wstring &candidate :
         kiki::native::setup_selections::
             vpxExecutableCandidatesForConfiguredUse(
                 state->setupSelections)) {
        if (kiki::native::visual_pinball_update::installedRevision(candidate, nullptr)) return candidate;
    }
    return {};
}

std::wstring discoverVpxExecutableForGuidedSetup(AppState *state) {
    if (!state) return {};
    for (const std::wstring &candidate :
         kiki::native::setup_selections::
             vpxExecutableCandidatesForGuidedSetup(
                 state->paths, state->setupSelections)) {
        if (kiki::native::visual_pinball_update::installedRevision(candidate, nullptr))
            return candidate;
    }
    return {};
}

bool vpxSupportReady(const std::wstring &executable) {
    return kiki::native::vpxsetup::inspect(executable).ready();
}

void adoptInstalledVpxRuntime(AppState *state,
                              const std::wstring &executable) {
    if (!state || executable.empty()) return;
    kiki::native::systems::loadDefinitions(executable);
    const auto support = kiki::native::vpxsetup::inspect(executable);
    if (!support.ready()) return;
    const std::wstring installedRuntime = kiki::native::machine_libraries::inDirectory(support.pluginDirectory);
    std::wstring error;
    if (!rememberSelectedRuntimeLibrary(state, installedRuntime, &error)) {
        state->log.write(L"[setup] installed runtime was not remembered: " +
                         error);
        return;
    }
    state->probe = kiki::native::probeRuntime(
        state->paths, installedRuntime, executable);
    setControlText(state->window, IdRuntime, installedRuntime);
    refreshRuntimeReadiness(state);
}

void vpxSetupStatus(const VpxSetupContext &context,
                    const std::wstring &message) {
    if (context.log) context.log->write(L"[vpx-setup] " + message);
    auto *copy = new std::wstring(message);
    if (!PostMessageW(context.window, kVpxSetupStatusMessage, 0,
                      reinterpret_cast<LPARAM>(copy)))
        delete copy;
}

bool ensureSelectedTableConfiguration(AppState *state, bool notify) {
    const auto *table = selectedSimpleTable(state);
    if (!table) return true;
    const std::wstring tableFile = selectedTableFile(state, *table);
    if (tableFile.empty()) return true;
    if (kiki::native::managed_vpx::existingTableSidecar(tableFile).empty()) {
        refreshSelectedTableReadiness(state);
        return false;
    }
    const std::wstring tableIni =
        kiki::native::managed_vpx::existingTableSidecar(tableFile);
    if (!tableIni.empty() &&
        !kiki::native::maintenance::readIniBoolean(
            tableIni, "Plugin.Kiki", "Enable", false)) {
        if (!notify) return true;
        const std::wstring prompt =
            L"VPX must load the Kiki plugin before this table's script runs, but this table does not currently set:\r\n\r\n"
            L"[Plugin.Kiki] Enable = 1\r\n\r\n"
            L"Kiki can repair only that setting in:\r\n" + tableIni +
            L"\r\n\r\nRepair it now? If this table is already open in VPX, close it before continuing.";
        if (kiki::native::notice::show(state->window, prompt.c_str(),
                        L"Enable Kiki for this table",
                        MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON1) != IDYES)
            return false;
        std::wstring enableError;
        if (!kiki::native::maintenance::setIniBoolean(
                tableIni, "Plugin.Kiki", "Enable", true,
                &enableError)) {
            state->log.write(L"[vpx-setup] table plugin enable failed: " +
                             enableError);
            kiki::native::notice::show(state->window, enableError.c_str(),
                        L"Table INI was not changed", MB_OK | MB_ICONERROR);
            return false;
        }
        state->log.write(L"[vpx-setup] enabled Kiki in " + tableIni);
    }
    return true;
}

}  // namespace kiki::gadget_app
