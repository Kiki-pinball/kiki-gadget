#include "KikiGadgetOperations.h"
#include "vps/VpsFeedbackDialog.h"

#include "../modules/game_library/stern/SternReleaseCatalog.h"
#include "../modules/launchpad/backglass/BackglassInstall.h"
#include "../modules/launchpad/backglass/BackglassWindow.h"

#include <filesystem>

namespace kiki::gadget_app {
// The Backglass button paints from this, so it is refreshed whenever the
// selection or the installed backglass changes.
void refreshSelectedBackglassState(AppState *state) {
    if (!state) return;
    const auto *table = selectedSimpleTable(state);
    const std::wstring tableFile =
        table ? selectedTableFile(state, *table) : std::wstring();
    state->backglassKnown = true;
    state->selectedBackglassInstalled =
        !tableFile.empty() && kiki::native::backglass::backglassInstalled(tableFile);
    if (HWND button = GetDlgItem(state->window, kMaintainBackglass))
        InvalidateRect(button, nullptr, TRUE);
}

void showSelectedGameBackglass(AppState *state) {
    const auto *table = state ? selectedSimpleTable(state) : nullptr;
    if (!table) return;
    if (table->integration == TableIntegration::PinFusion) {
        const auto action = kiki::native::choice::show(state->window, L"Pin-Fusion backglass",
            L"Choose what to configure", L"Backglass artwork and the game's display are separate.",
            {{1, L"Download or install a backglass", L"Choose directB2S artwork for this table"},
             {2, L"Configure the game display", L"Choose a monitor, position, size and display mode"}},
            1, dialogTheme(state));
        if (action == 2) { showPinFusionDisplaySettings(state); return; }
        if (action != 1) return;
        table = selectedSimpleTable(state);
        if (!table) return;
    }
    refreshSelectedBackglassState(state);
    kiki::native::backglass::BackglassContext context;
    context.sharedAccess = state->sharedAccess;
    context.tablePath = selectedTableFile(state, *table);
    context.folderNamedCompanions = kiki::native::companion_files::folderNamesPreferred(
        context.tablePath, tableCompanionMode(state, context.tablePath));
    context.gameDisplayName = selectedDashboardDisplayName(state);
    const SelectedGameIdentity identity = selectedGameIdentity(state);
    // Translite lookup needs the game ID even without a Stern catalog match.
    context.gameId = identity.gameId;
    if (identity.known()) {
        context.sternTitle = identity.title;
        context.edition = identity.edition;
        context.year = identity.year;
    } else {
        context.sternTitle = context.gameDisplayName;
    }
    context.launchpadPalette = state->workbench.launchpadPalette;
    context.paths = &state->paths;
    context.showFeedback = vps_ui::feedbackHandler(state->paths.configDirectory, context.launchpadPalette);
    context.log = &state->log;
    context.reportStatus = [state](const std::wstring &text) {
        appendStatus(state, text);
        refreshSelectedBackglassState(state);
    };
    if (context.tablePath.empty()) {
        kiki::native::notice::show(
            state->window,
            L"Choose this game's .vpx table first; a backglass is installed "
            L"beside the table file.",
            L"No table chosen", MB_OK | MB_ICONINFORMATION);
        return;
    }
    kiki::native::backglass::showBackglassWindow(
        state->window, GetModuleHandleW(nullptr), context);
}

}  // namespace kiki::gadget_app
