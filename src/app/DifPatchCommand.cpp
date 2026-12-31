#include "KikiGadgetOperations.h"
#include "DifPatchCommand.h"
#include "TableFileAcceptance.h"
#include "modules/vpx/table_script/TableScript.h"

namespace kiki::gadget_app {
namespace {
constexpr auto patchTitle = L"Apply DIF patch";

void patchNotice(AppState *state, const std::wstring &message) {
    native::notice::show(state->window, message.c_str(), patchTitle, MB_OK | MB_ICONINFORMATION);
}

fs::path copyName(const fs::path &base) {
    for (int i = 1; i <= 100; ++i) {
        const auto suffix = i == 1 ? std::wstring() : L" " + std::to_wstring(i);
        const auto path = base.parent_path() / (base.stem().wstring() + L" (patched" + suffix + L").vpx");
        std::error_code ec;
        if (fs::exists(path, ec) || ec) continue;
        if (!fs::exists(fs::path(path).replace_extension(L".vbs"), ec) && !ec) return path;
    }
    return {};
}
}

void applyTableDif(AppState *state) {
    if (!state || state->closeDeadline || state->startupLoading || !libraryInventoryCanChange(state)) return;
    const auto *game = selectedSimpleTable(state);
    if (!game || game->standaloneExtractedRoot) return;
    const auto directory = game->directory;
    const auto selected = selectedTableFile(state, *game);
    fs::path base = selected;
    if (base.empty() || !native::regularFile(selected))
        base = choosePath(state->window, false, L"Choose the original VPX table", vpxTablePicker(directory));
    if (base.empty()) return;
    if (!vpxTableFileInsideGameFolder(base.wstring(), directory))
        return patchNotice(state, L"Choose the original .vpx file inside this game's folder.");
    const auto patch = choosePath(state->window, false, L"Choose a VPURemix patch",
        {directory, L"VPURemix patches", L"*.dif;*.diff"});
    if (patch.empty()) return;
    const auto target = copyName(base);
    if (target.empty()) return patchNotice(state, L"No free filename for a patched copy in this folder.");
    const auto script = native::table_script::localOverride(target);
    if (!script.empty())
        return patchNotice(state, L"A separate script would override the patched table. Check this file first:\r\n" + script.wstring());
    const auto message = L"Original: " + base.filename().wstring() + L"\r\nPatch: " +
        fs::path(patch).filename().wstring() + L"\r\nNew table: " + target.filename().wstring() +
        L"\r\n\r\nUse a trusted patch made for this exact, unmodified version. "
        L"Gadget will check and select the new copy. The original stays in place.";
    if (native::notice::show(state->window, message.c_str(), patchTitle,
            MB_OKCANCEL | MB_ICONQUESTION | MB_DEFBUTTON2) != IDOK) return;
    if (!libraryInventoryCanChange(state) || state->closeDeadline) return;
    const auto paths = state->paths;
    if (!state->vpxLaunchPreparation.start([paths, base, patch, target](const auto &cancel) {
        native::table_launch::Result result;
        const auto started = GetTickCount64();
        try {
            result.error = native::table_script::applyDif(paths.applicationDirectory, paths.dataRoot,
                                                          base, patch, target, cancel);
        } catch (const std::exception &e) {
            result.error = native::wide(e.what());
        }
        result.elapsedMs = GetTickCount64() - started;
        return result;
    })) return patchNotice(state, L"Finish the current table operation and try again.");
    state->afterVpxLaunchPreparation = [state, directory, selected, target](const auto &result) {
        state->vpxLoadingProgress.close(false);
        if (result.error == L"Cancelled") return;
        if (!result.error.empty()) return patchNotice(state, result.error);
        const auto *current = selectedSimpleTable(state);
        if (!current || !samePath(current->directory, directory) ||
            selectedTableFile(state, *current) != selected ||
            !selectGameTableFile(state, *current, target.wstring(), true, false, false))
            return patchNotice(state, L"Patched copy saved. Use Choose VPX table to select it:\r\n" + target.wstring());
        appendStatus(state, L"Verified and selected " + target.filename().wstring());
        refreshSimpleSelection(state);
        highlightVpxNextStep(state);
    };
    auto &progress = state->vpxLoadingProgress;
    progress.show(GetModuleHandleW(nullptr), state->window, patchTitle, state->workbench.launchpadPalette,
        [state] {
            state->vpxLaunchPreparation.requestCancel();
            state->vpxLoadingProgress.disableCancel();
        }, native::progress_popup::OwnerMode::KeepInteractive);
    progress.setStatus(L"Applying patch and checking the new table...", target.filename().wstring());
    progress.setIndeterminate(true);
    refreshRunInVpxAction(state);
    refreshRomAction(state);
    usePollTimerInterval(state, 50);
}
} // namespace kiki::gadget_app
