#include "KikiGadgetOperations.h"
#include "vps/VpsFeedbackDialog.h"
#include "modules/vpx/setup/PinFusionSupport.h"

#include "../modules/launchpad/backglass/BackglassWindow.h"
#include "../modules/launchpad/backglass/TopperInstall.h"
#include "modules/launchpad/artwork/DndTopperArtwork.h"

namespace kiki::gadget_app {

/* The Topper window is the Backglass tool in MediaKind::Topper: community
 * topper images and videos from the spreadsheet alongside a control for
 * the game's own Kiki topper. This file only
 * builds the window's context — the state answers and choice recorders
 * it needs from the app. */
void showSelectedGameTopper(AppState *state) {
    if (!state) return;
    const auto *table = selectedSimpleTable(state);
    if (!table) return;
    if (table->integration == TableIntegration::PinFusion &&
        !kiki::native::pinfusion::topperRendererAvailable(state->setupSelections.selectedVpxExecutable,
            kiki::native::managed_vpx::existingTableSidecar(selectedTableFile(state, *table)), vpxSettingsIniPath(state)))
        kiki::native::notice::show(state->window,
            L"You can download topper media now. To display it, install and enable the Kiki VPX plugin in this VPX installation. Pin-Fusion still runs the game.",
            L"Topper playback needs its renderer", MB_OK | MB_ICONINFORMATION);
    refreshSelectedTopperState(state);
    kiki::native::backglass::BackglassContext context;
    context.sharedAccess = state->sharedAccess;
    context.kind = kiki::native::backglass::MediaKind::Topper;
    context.tablePath = selectedTableFile(state, *table);
    context.folderNamedCompanions = kiki::native::companion_files::folderNamesPreferred(
        context.tablePath, tableCompanionMode(state, context.tablePath));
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
    context.reportStatus = [state](const std::wstring &text) {
        appendStatus(state, text);
        refreshSelectedTopperState(state);
    };
    if (selectedTableUsesKiki(state)) context.openTopperSettings = [state] {
        showGameRuntimeOptionsWindow(state);
    };
    context.kikiLedTopper = selectedKikiLedTopper(state);
    /* Kiki toppers show the running game, so activation waits for ROM setup. */
    const std::wstring menuSource = selectedTopperSourceForMenu(state);
    context.kikiTopperActive = selectedTableUsesKiki(state) && state->selectedTopperOn &&
        (menuSource == L"kiki" ||
         (menuSource.empty() &&
          !kiki::native::backglass::topperInstalled(context.tablePath) &&
          !kiki::native::backglass::staticTopperImageInstalled(context.tablePath)));
    if (selectedTableUsesKiki(state) && !selectedRomReady(state))
        context.kikiPromptBlocked =
            L"This game has a Kiki topper. Set up its ROM first, then open "
            L"Topper again to turn it on.";
    else
        // A downloaded topper being on must not hide the way back to Kiki's.
        context.offerKikiTopper = selectedTableUsesKiki(state) && (context.kikiLedTopper || context.sharedAccess);
    context.topperOn = state->selectedTopperOn;
    context.topperOnNow = [state] { return state->selectedTopperOn; };
    /* Which source the next launch shows, for the manager's "Showing now"
     * row: the per-game choice, or the automatic resolution (an installed
     * download outranks the Kiki topper). */
    context.activeTopperKind = [state]() -> std::wstring {
        if (!state->selectedTopperOn) return {};
        const std::wstring source = selectedTopperSourceForMenu(state);
        if (source == L"kiki" || source == L"video" || source == L"image") return source;
        const auto *selected = selectedSimpleTable(state);
        const std::wstring file =
            selected ? selectedTableFile(state, *selected) : std::wstring();
        return kiki::native::backglass::topperInstalled(file) ? L"video"
            : kiki::native::backglass::staticTopperImageInstalled(file) ? L"image" : L"kiki";
    };
    context.onKikiTopperActivated = [state] {
        activateSelectedKikiTopper(state);
    };
    context.onTopperOff = [state] {
        setSelectedTopperSource(state, L"off");
    };
    /* Turning on releases the choice to automatic and makes sure VPX's
     * window exists — never a runtime setting, so no game restart. The
     * window goes first so the recomputed On state can see it. */
    context.onTopperOn = [state] {
        ensureVpxTopperWindowOn(state);
        setSelectedTopperSource(state, L"");
    };
    context.onSwitchToDownloads = [state](bool image) {
        const auto *selected = selectedSimpleTable(state);
        if (!selected) return;
        auto *selection = gameSelection(state, *selected, true);
        /* Installing a download is an explicit "show this": it releases a
         * Kiki choice AND a per-game off, so the new media is never
         * invisibly outranked or suppressed. */
        const std::wstring wanted = image ? L"image"
            : selection->topperSource == L"video" ? L"video" : L"";
        if (selection->topperSource != wanted) {
            selection->topperSource = wanted;
            std::wstring error;
            if (!kiki::native::workbench::saveSettings(
                    state->paths, state->workbench, &error)) {
                appendStatus(state, L"Topper choice was not saved: " + error);
                return;
            }
            appendStatus(state,
                         L"Topper choice is the installed download; it "
                         L"takes over.");
        }
        ensureVpxTopperWindowOn(state);
        refreshSelectedTopperState(state);
    };
    if (context.tablePath.empty()) {
        const auto profile = selectedTableProfileId(state, *table);
        if (selectedRomReady(state) && (kiki::native::artwork::needsDndTopperPhotos(profile) ||
                                        kiki::native::artwork::venomTopper(profile))) {
            // ROM-only games have no VPX sidecar or media collection to manage.
            if (state->selectedTopperOn) showGameRuntimeOptionsWindow(state);
            else activateSelectedKikiTopper(state);
            return;
        }
        kiki::native::notice::show(
            state->window,
            L"Choose this game's .vpx table first; a topper is installed "
            L"beside the table file.",
            L"No table chosen", MB_OK | MB_ICONINFORMATION);
        return;
    }
    kiki::native::backglass::showBackglassWindow(
        state->window, GetModuleHandleW(nullptr), context);
}

}  // namespace kiki::gadget_app
