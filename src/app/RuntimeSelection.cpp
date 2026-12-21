#include "modules/runtime/loading/MachineLibraryNames.h"
#include "KikiGadgetOperations.h"
#include "modules/game_import/stern_download/SternDownloadPlan.h"
#include "ModernPathPicker.h"
#include "../modules/game_library/paths/NearbyFolder.h"

#include <commdlg.h>
#include <shlobj.h>
#include <shobjidl.h>

namespace kiki::gadget_app {
namespace {

using runtime_selection_detail::AttemptOutcome;
using runtime_selection_detail::PickerAttempt;
using runtime_selection_detail::chooseModernPath;
using runtime_selection_detail::startModernDialogIn;

std::wstring hexadecimalError(unsigned long error) {
    wchar_t text[16]{};
    swprintf_s(text, L"0x%08lX", error);
    return text;
}

void reportPickerFailure(HWND owner, const wchar_t *title,
                         unsigned long primaryError,
                         unsigned long fallbackError) {
    const std::wstring task = title && *title ? title : L"Select a path";
    const std::wstring detail =
        L"Windows could not open either available selection dialog.\r\n\r\n"
        L"Compatibility dialog: " + hexadecimalError(primaryError) +
        L"\r\nModern dialog: " + hexadecimalError(fallbackError) +
        L"\r\n\r\nRestarting Windows Explorer or Windows may restore the system picker.";
    OutputDebugStringW((L"[picker] " + task + L": " + detail + L"\r\n").c_str());
    kiki::native::notice::show(owner, detail.c_str(), L"Windows selection dialog failed",
                MB_OK | MB_ICONERROR);
}

// The classic filter is one buffer of NUL-separated label/pattern pairs.
std::wstring classicFilter(const PathPicker &picker) {
    std::wstring filter;
    if (picker.filterPattern) {
        filter += picker.filterLabel ? picker.filterLabel : picker.filterPattern;
        filter.push_back(L'\0');
        filter += picker.filterPattern;
        filter.push_back(L'\0');
    }
    filter += L"All files";
    filter.push_back(L'\0');
    filter += L"*.*";
    filter.push_back(L'\0');
    filter.push_back(L'\0');
    return filter;
}

PickerAttempt chooseClassicFile(HWND owner, const wchar_t *title,
                                const PathPicker &picker) {
    std::vector<wchar_t> path(32768, L'\0');
    const std::wstring filter = classicFilter(picker);
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = owner;
    dialog.lpstrFile = path.data();
    dialog.nMaxFile = static_cast<DWORD>(path.size());
    dialog.lpstrFilter = filter.c_str();
    dialog.nFilterIndex = 1;
    dialog.lpstrInitialDir =
        picker.startIn.empty() ? nullptr : picker.startIn.c_str();
    dialog.lpstrTitle = title;
    dialog.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST |
                   OFN_NOCHANGEDIR;
    const bool selected = GetOpenFileNameW(&dialog) != FALSE;
    const DWORD error = selected ? 0 : CommDlgExtendedError();
    const AttemptOutcome outcome =
        runtime_selection_detail::classicFileOutcome(selected, error);
    return {outcome,
            selected ? std::wstring(path.data()) : std::wstring(), error};
}

// The folder tree has no initial-directory field; it takes the start
// folder through this callback once the dialog exists.
int CALLBACK selectStartFolder(HWND window, UINT message, LPARAM,
                               LPARAM startIn) {
    if (message == BFFM_INITIALIZED && startIn)
        SendMessageW(window, BFFM_SETSELECTIONW, TRUE, startIn);
    return 0;
}

std::wstring chooseClassicFolder(HWND owner, const wchar_t *title,
                                 const PathPicker &picker) {
    BROWSEINFOW dialog{};
    dialog.hwndOwner = owner;
    dialog.lpszTitle = title;
    dialog.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    if (!picker.startIn.empty()) {
        dialog.lpfn = selectStartFolder;
        dialog.lParam = reinterpret_cast<LPARAM>(picker.startIn.c_str());
    }
    PIDLIST_ABSOLUTE selected = SHBrowseForFolderW(&dialog);
    if (!selected) return {};
    PWSTR path = nullptr;
    const bool resolved =
        SUCCEEDED(SHGetNameFromIDList(selected, SIGDN_FILESYSPATH, &path));
    const std::wstring result = resolved && path ? path : L"";
    CoTaskMemFree(path);
    CoTaskMemFree(selected);
    return result;
}

}  // namespace

std::wstring choosePath(HWND owner, bool directory, const wchar_t *title,
                        const PathPicker &picker) {
    if (directory) {
        const PickerAttempt modern =
            chooseModernPath(owner, true, title, picker);
        if (modern.outcome == AttemptOutcome::Selected) return modern.path;
        if (modern.outcome == AttemptOutcome::Cancelled) return {};
        OutputDebugStringW(
            (L"[picker] Modern folder dialog failed (" +
             hexadecimalError(modern.error) +
             L"); trying the compatibility dialog.\r\n").c_str());
        return chooseClassicFolder(owner, title, picker);
    }

    const PickerAttempt classic = chooseClassicFile(owner, title, picker);
    if (classic.outcome == AttemptOutcome::Selected) return classic.path;
    if (classic.outcome == AttemptOutcome::Cancelled) return {};
    OutputDebugStringW(
        (L"[picker] Compatibility file dialog failed (" +
         hexadecimalError(classic.error) +
         L"); trying the modern dialog.\r\n").c_str());
    const PickerAttempt modern =
        chooseModernPath(owner, false, title, picker);
    if (modern.outcome == AttemptOutcome::Selected) return modern.path;
    if (modern.outcome == AttemptOutcome::Cancelled) return {};
    reportPickerFailure(owner, title, classic.error, modern.error);
    return {};
}

std::wstring importDownloadsFolder(const AppState *state) {
    namespace nearby = kiki::native::nearby;
    namespace downloads = kiki::native::stern_download;
    const auto parent = downloads::downloadRoot(storageParent(state, L"images"),
        state->setupSelections.selectedTablesDirectory, state->paths.cacheDirectory);
    return nearby::folder({downloads::downloadsFolder(parent), nearby::shellDownloadsFolder()});
}

std::wstring chooseDashboardArtwork(HWND owner, const std::wstring &startIn) {
    IFileOpenDialog *dialog = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr,
                                CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))))
        return {};
    DWORD options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST |
                       FOS_PATHMUSTEXIST);
    dialog->SetTitle(L"Choose an image for this dashboard item");
    const COMDLG_FILTERSPEC filters[] = {
        {L"Image files", L"*.png;*.jpg;*.jpeg;*.webp;*.bmp;*.gif;*.tif;*.tiff"},
        {L"All files", L"*.*"}};
    dialog->SetFileTypes(static_cast<UINT>(std::size(filters)), filters);
    startModernDialogIn(dialog, startIn);
    std::wstring path;
    if (SUCCEEDED(dialog->Show(owner))) {
        IShellItem *item = nullptr;
        if (SUCCEEDED(dialog->GetResult(&item))) {
            PWSTR selected = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &selected))) {
                path = selected;
                CoTaskMemFree(selected);
            }
            item->Release();
        }
    }
    dialog->Release();
    return path;
}

std::wstring backupTimestamp() {
    SYSTEMTIME time{};
    GetLocalTime(&time);
    wchar_t value[32]{};
    swprintf_s(value, L"%04u%02u%02u-%02u%02u%02u", time.wYear,
               time.wMonth, time.wDay, time.wHour, time.wMinute,
               time.wSecond);
    return value;
}

std::wstring sharedRuntimeDestination(AppState *state) {
    const auto vpx = findVpxExecutable(state);
    if (!vpx.empty()) return kiki::native::joinPath(
        kiki::native::vpxsetup::pluginDirectory(vpx), kiki::native::machine_libraries::runtime);
    if (kiki::native::regularFile(state->setupSelections.selectedRuntimeLibrary))
        return kiki::native::machine_libraries::migratedSelection(state->setupSelections.selectedRuntimeLibrary);
    return state->probe.ready ? state->probe.path : std::wstring();
}

bool configureSelectedRuntime(AppState *state, const std::wstring &selected,
                              bool replaceShared, std::wstring *error) {
    if (state->runtime->running() || state->remoteSession.running() ||
        state->managedVpxProcess || state->vpxSetupRunning.load()) {
        *error = L"Stop the game and finish any support installation before changing the runtime.";
        return false;
    }
    const auto probe = kiki::native::probeRuntime(state->paths, selected,
        state->setupSelections.selectedVpxExecutable);
    if (!probe.ready) { *error = probe.detail; return false; }
    const auto destination = sharedRuntimeDestination(state);
    std::wstring configured = selected;
    if (!destination.empty() && _wcsicmp(destination.c_str(), selected.c_str()) != 0) {
        if (!replaceShared) {
            *error = L"To use this DLL, enable replacement of the shared runtime shown above, then save again.";
            return false;
        }
        if (!kiki::native::maintenance::replaceFileTransactionally(selected,
                destination, backupTimestamp(), error)) return false;
        configured = destination;
    }
    const auto configuredProbe = kiki::native::probeRuntime(state->paths, configured,
        state->setupSelections.selectedVpxExecutable);
    if (!configuredProbe.ready) { *error = configuredProbe.detail; return false; }
    if (!rememberSelectedRuntimeLibrary(state, configured, error)) return false;
    state->probe = configuredProbe;
    setControlText(state->window, IdRuntime, configured);
    refreshRuntimeReadiness(state);
    return true;
}

bool chooseAndConfigureRuntime(AppState *state) {
    const auto destination = sharedRuntimeDestination(state);
    const auto selected = choosePath(state->window, false, L"Locate a Kiki runtime DLL",
        runtimeLibraryPicker(kiki::native::nearby::folder(
            {kiki::native::directoryOf(destination), state->probe.path,
             state->setupSelections.selectedRuntimeLibrary})));
    if (selected.empty()) return false;
    const bool replacing = !destination.empty() && _wcsicmp(destination.c_str(), selected.c_str()) != 0;
    if (replacing && kiki::native::notice::show(state->window,
            (L"Replace the shared runtime used by direct ROM tests and VPX?\r\n\r\n" + destination).c_str(),
            L"Choose how to use this runtime", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
        return false;
    std::wstring error;
    if (configureSelectedRuntime(state, selected, replacing, &error)) return true;
    kiki::native::notice::show(state->window, error.c_str(), L"Runtime was not changed", MB_OK | MB_ICONWARNING);
    return false;
}

bool confirmRuntimeForUse(AppState *state) {
    if (state->setupSelections.runtimeWasSelected()) {
        const auto resolution =
            kiki::native::runtime_selection::resolveConfiguredRuntime(
                state->paths, state->setupSelections,
                [&](const std::wstring &candidate) {
                    return kiki::native::probeRuntime(
                        state->paths, candidate,
                        state->setupSelections.selectedVpxExecutable);
                });
        for (const auto &attempt : resolution.attempts)
            state->log.write(L"[runtime] checked " + attempt.path + L": " +
                             attempt.probe.detail);
        if (resolution.ready()) {
            state->probe = resolution.probe;
            if (resolution.changedSavedSelection) {
                std::wstring saveError;
                if (!rememberSelectedRuntimeLibrary(state,
                                                     resolution.selectedPath,
                                                     &saveError)) {
                    state->log.write(
                        L"[runtime] recovered with a healthy installation, but could not persist it: " +
                        saveError);
                } else {
                    state->log.write(
                        L"[runtime] replaced a stale saved selection with the healthy runtime beside the selected VPX installation");
                }
                setControlText(state->window, IdRuntime,
                               resolution.selectedPath);
                refreshRuntimeReadiness(state);
            }
            return true;
        }
        state->probe = resolution.probe;
        std::wstring detail =
            kiki::native::runtime_selection::attemptedRuntimeFailures(
                resolution);
        if (detail.empty())
            detail = L"None of the configured runtime locations contained a usable installation.";
        offerRuntimeInstallationRecovery(state, detail);
        return false;
    }
    state->probe = kiki::native::probeRuntime(
        state->paths, {}, state->setupSelections.selectedVpxExecutable);
    if (!state->probe.ready) return chooseAndConfigureRuntime(state);
    const std::wstring prompt =
        L"Kiki found this runtime DLL:\r\n\r\n" + state->probe.path +
        L"\r\n\r\nUse this DLL?\r\n\r\nChoose No to select a different one.";
    const int answer = kiki::native::notice::show(state->window, prompt.c_str(),
                                   L"Confirm runtime DLL",
                                   MB_YESNOCANCEL | MB_ICONQUESTION);
    if (answer == IDCANCEL) return false;
    if (answer == IDNO) return chooseAndConfigureRuntime(state);
    std::wstring error;
    if (!rememberSelectedRuntimeLibrary(state, state->probe.path, &error)) {
        kiki::native::notice::show(state->window, error.c_str(),
                    L"Runtime setting was not saved", MB_OK | MB_ICONERROR);
        return false;
    }
    setControlText(state->window, IdRuntime,
                   state->setupSelections.selectedRuntimeLibrary);
    return true;
}

}  // namespace kiki::gadget_app
