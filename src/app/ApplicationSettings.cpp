#include "KikiGadgetOperations.h"
#include "modules/runtime/packages/SystemDefinitionLoader.h"

namespace kiki::gadget_app {

std::wstring controlText(HWND window, int id) {
    HWND control = GetDlgItem(window, id);
    const int length = GetWindowTextLengthW(control);
    std::vector<wchar_t> buffer(static_cast<size_t>(length) + 1);
    if (length) GetWindowTextW(control, buffer.data(), length + 1);
    return std::wstring(buffer.data(), static_cast<size_t>(length));
}

void setControlText(HWND window, int id, const std::wstring &text) {
    SetWindowTextW(GetDlgItem(window, id), text.c_str());
}

void applySharedSetupSelectionsToLegacyConsumers(AppState *state) {
    if (!state) return;
    kiki::native::systems::loadDefinitions(findVpxExecutable(state));
    state->workbench.vpxExecutable =
        state->setupSelections.selectedVpxExecutable;
    state->workbench.tablesRoot =
        state->setupSelections.selectedTablesDirectory;
    state->settings.runtimePath =
        state->setupSelections.selectedRuntimeLibrary;
}

bool persistSharedSetupSelections(
    AppState *state,
    const kiki::native::setup_selections::Locations &selections,
    std::wstring *error) {
    if (!state) return false;
    std::wstring detail;
    if (!kiki::native::setup_selections::save(state->paths, selections,
                                               &detail)) {
        if (error) *error = detail;
        return false;
    }
    state->setupSelections = selections;
    applySharedSetupSelectionsToLegacyConsumers(state);
    if (!kiki::native::saveLaunchSettings(state->paths, state->settings,
                                           &detail) ||
        !kiki::native::workbench::saveSettings(state->paths, state->workbench,
                                                &detail)) {
        state->log.write(
            L"[setup] shared selections were saved, but a legacy consumer could not be synchronized: " +
            detail);
        if (error) *error = detail;
        return false;
    }
    if (error) error->clear();
    return true;
}

bool rememberSelectedVpxExecutable(AppState *state,
                                   const std::wstring &executable,
                                   std::wstring *error) {
    if (!state) return false;
    auto selections = state->setupSelections;
    selections.selectedVpxExecutable = executable;
    return persistSharedSetupSelections(state, selections, error);
}

bool rememberSelectedTablesDirectory(AppState *state,
                                     const std::wstring &directory,
                                     std::wstring *error) {
    if (!state) return false;
    auto selections = state->setupSelections;
    selections.selectedTablesDirectory = directory;
    return persistSharedSetupSelections(state, selections, error);
}

bool rememberSelectedRuntimeLibrary(AppState *state,
                                    const std::wstring &runtime,
                                    std::wstring *error) {
    if (!state) return false;
    auto selections = state->setupSelections;
    selections.selectedRuntimeLibrary = runtime;
    return persistSharedSetupSelections(state, selections, error);
}


void appendStatus(AppState *state, const std::wstring &message) {
    if (!state) return;
    state->log.write(message);
    HWND status = GetDlgItem(state->window, IdStatus);
    int length = GetWindowTextLengthW(status);
    if (length > 24000) {
        SetWindowTextW(status, L"");
        length = 0;
    }
    SendMessageW(status, EM_SETSEL, length, length);
    const std::wstring line = message + L"\r\n";
    SendMessageW(status, EM_REPLACESEL, FALSE,
                 reinterpret_cast<LPARAM>(line.c_str()));
    SendMessageW(status, EM_SCROLLCARET, 0, 0);
}

void readSettingsFromControls(AppState *state) {
    const auto copyIfPresent = [&](int id, std::wstring *value) {
        if (GetDlgItem(state->window, id))
            *value = controlText(state->window, id);
    };
    copyIfPresent(IdGame, &state->settings.gamePath);
    copyIfPresent(IdSysroot, &state->settings.sysrootPath);
    copyIfPresent(IdState, &state->settings.statePath);
    copyIfPresent(IdProfile, &state->settings.profileId);
    copyIfPresent(IdRuntime, &state->settings.runtimePath);
    copyIfPresent(IdOpenH264, &state->settings.openH264Path);
    if (HWND decode = GetDlgItem(state->window, IdVideoDecode))
        state->settings.videoDecode =
            SendMessageW(decode, BM_GETCHECK, 0, 0) == BST_CHECKED;
}

void writeSettingsToControls(AppState *state) {
    setControlText(state->window, IdGame, state->settings.gamePath);
    setControlText(state->window, IdSysroot, state->settings.sysrootPath);
    setControlText(state->window, IdState, state->settings.statePath);
    setControlText(state->window, IdProfile, state->settings.profileId);
    setControlText(state->window, IdRuntime, state->settings.runtimePath);
    setControlText(state->window, IdOpenH264, state->settings.openH264Path);
    SendMessageW(GetDlgItem(state->window, IdVideoDecode), BM_SETCHECK,
                 state->settings.videoDecode ? BST_CHECKED : BST_UNCHECKED, 0);
}

}  // namespace kiki::gadget_app
