#include "KikiGadgetOperations.h"
#include "vps/VpsFeedbackDialog.h"
#include "modules/runtime/packages/SystemTableSetup.h"
#include "PinMameRomFlow.h"
#include "modules/vpx/setup/VpmuSetup.h"
#include "modules/runtime/host/SystemRetirement.h"
#include "modules/launchpad/backglass/BackglassWindow.h"
#include "modules/vpx/table_script/PinMameRoms.h"

namespace kiki::gadget_app {
namespace {
namespace roms = kiki::native::pinmame_roms;

void showVpmuSetup(AppState *state, const native::TableEntry &table) {
    const auto file = selectedTableFile(state, table);
    if (file.empty()) return;
    const auto global = vpxSettingsIniPath(state);
    const auto sidecar = native::managed_vpx::existingTableSidecar(file);
    const auto advice = native::vpmu_setup::pluginAdvice(findVpxExecutable(state), global, sidecar);
    const auto rom = native::vpmu_setup::romAdvice(file, table.pinMameRom.name, global, sidecar);
    const auto choice = native::choice::show(state->window, L"VPMU setup",
        advice.empty() ? L"VPMU plugin found and enabled" : L"Check VPMU in Visual Pinball",
        advice.empty() ? rom : advice + L"\r\n\r\n" + rom,
        {{1, L"VPMU setup guide", L"Open the project's installation and ROM instructions"},
         {2, L"Close", L"Keep the current configuration"}}, 2, dialogTheme(state));
    if (choice == 1 && reinterpret_cast<INT_PTR>(ShellExecuteW(state->window, L"open",
            L"https://github.com/VPMUnleashed/vpmu#readme", nullptr, nullptr, SW_SHOWNORMAL)) <= 32)
        native::notice::show(state->window, L"Could not open the VPMU guide in your browser.",
                             L"VPMU setup", MB_OK | MB_ICONWARNING);
}
}

void refreshRomAction(AppState *state) {
    const auto *table = selectedSimpleTable(state);
    HWND button = GetDlgItem(state->window, IdSimpleRunRom);
    // A system start that is still waiting can be abandoned from here, whatever
    // the selected table's integration; a stopped one may still be shutting down.
    if (state->romStart.busy() && state->romStartAbort && !state->romStartAbort->load()) {
        SetWindowTextW(button, L"Cancel start");
        EnableWindow(button, TRUE);
        return;
    }
    if (state->runtime->stopPending() || (!state->runtime->running() && kiki::native::system_retirement::pending())) {
        SetWindowTextW(button, L"Stopping game...");
        EnableWindow(button, FALSE);
        return;
    }
    if (!table) { EnableWindow(button, FALSE); return; }
    if (table->integration == TableIntegration::Kiki) {
        const bool loading = state->romStart.busy() || (state->vpxSaveSnapshot.busy() || state->vpxLaunchPreparation.busy()) || state->gamePreparationStatus.loading();
        SetWindowTextW(button, state->runtime->running() ? L"Stop ROM"
            : loading ? L"Loading game data..." : selectedRomReady(state) ? L"Run ROM" : L"Set up ROM");
        EnableWindow(button, state->runtime->running() || !loading);
        return;
    }
    using kiki::native::table_script::RomRequirement;
    if (table->integration == TableIntegration::Vpmu) {
        SetWindowTextW(button, L"VPMU setup");
        EnableWindow(button, TRUE);
        return;
    }
    const bool none = table->pinMameRom.requirement == RomRequirement::None;
    SetWindowTextW(button, none ? L"No ROM needed" : L"Find ROM");
    EnableWindow(button, table->integration == TableIntegration::Vpx && !none);
}

/* The ROM window is the Backglass tool in MediaKind::Rom. This only builds
 * its context, the way TopperWindowContext.cpp does for toppers; listing,
 * sign-in, download, browser hand-off and install live in the window. */
void findSelectedPinMameRom(AppState *state) {
    const auto *table = selectedSimpleTable(state);
    if (!table) return;
    if (table->integration == TableIntegration::Vpmu) return showVpmuSetup(state, *table);
    if (table->integration != TableIntegration::Vpx) return;
    if (table->pinMameRom.requirement != kiki::native::table_script::RomRequirement::Required) {
        kiki::native::notice::show(state->window,
            L"Gadget could not resolve this script's required VPinMAME ROM name. Choose Table type > PinMAME table from the table's menu to name the ROM set yourself.",
            L"ROM name could not be identified", MB_OK | MB_ICONINFORMATION);
        return;
    }
    namespace backglass = kiki::native::backglass;
    backglass::BackglassContext context;
    context.kind = backglass::MediaKind::Rom;
    context.tablePath = selectedTableFile(state, *table);
    if (context.tablePath.empty()) {
        kiki::native::notice::show(state->window,
            L"Choose this game's .vpx table first; the ROM is installed beside the table file.",
            L"No table chosen", MB_OK | MB_ICONINFORMATION);
        return;
    }
    context.requestedRomName = kiki::native::wide(table->pinMameRom.name);
    context.romName = kiki::native::wide(roms::resolvedName(context.tablePath, table->pinMameRom.name));
    if (context.romName.empty()) {
        kiki::native::notice::show(state->window,
            L"Check this table's pinmame\\alias.txt: its matching ROM alias has an invalid target.",
            L"Invalid ROM alias", MB_OK | MB_ICONWARNING);
        return;
    }
    context.gameDisplayName = selectedDashboardDisplayName(state);
    const SelectedGameIdentity identity = selectedGameIdentity(state);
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
    /* An install or removal changes the table's launch readiness and the
     * ROM button's state. */
    context.reportStatus = [state](const std::wstring &text) {
        appendStatus(state, text);
        refreshSelectedTableReadiness(state);
        refreshSimpleSelection(state);
    };
    backglass::showBackglassWindow(state->window, GetModuleHandleW(nullptr), context);
}
} // namespace kiki::gadget_app
