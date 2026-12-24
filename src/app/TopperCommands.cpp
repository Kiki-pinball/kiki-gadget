#include "KikiGadgetOperations.h"
#include "modules/vpx/setup/PinFusionSupport.h"

#include "../modules/diagnostics/logs/LogLocations.h"
#include "../modules/launchpad/backglass/BackglassWindow.h"
#include "../modules/launchpad/backglass/TopperInstall.h"
#include "../modules/vpx/setup/TopperWindowSetup.h"
#include "../modules/workspace/tooling/PlayfieldBundleResources.h"
#include "../modules/workspace/tooling/TopperLayoutExport.h"
#include "modules/launchpad/artwork/ArtworkAvailability.h"
#include "modules/launchpad/artwork/DndTopperArtwork.h"

#include "modules/updates/installation/FrontendMaintenance.h"

#include <algorithm>
#include <filesystem>

namespace kiki::gadget_app {

void downloadEnabledTopperArtwork(AppState *state, const kiki::native::TableEntry *only) {
    using namespace kiki::native;
    if (state->dndTopperDeferred || state->downloadingDndTopper) return;
    state->artworkInstalled.dndTopper =
        artwork::installed(state->paths.dataRoot, artwork::dnd_topper);
    if (state->artworkInstalled.dndTopper) return;
    const auto enabled = [&](const TableEntry &table) {
        const auto profile = only ? selectedTableProfileId(state, table) : table.profileId;
        if (!artwork::needsDndTopperPhotos(profile)) return false;
        const auto *selection = gameSelection(state, table, false);
        const auto file = selectedTableFile(state, table);
        return artwork::restoreDndPhotos(profile, selection ? selection->topperSource : L"",
            rom_launch::effectiveRuntimeOption(state->workbench, selection, rom_launch::RuntimeOption::Topper),
            backglass::topperInstalled(file), backglass::staticTopperImageInstalled(file));
    };
    if (only ? enabled(*only) : std::any_of(state->tables.begin(), state->tables.end(), enabled))
        requestDndTopperArtwork(state, true);
}

/* Whether the selected game's bundle carries a live-LED Kiki topper. */
bool selectedKikiLedTopper(AppState *state) {
    const auto *table = selectedSimpleTable(state);
    if (!table) return false;
    const std::wstring profile = selectedTableProfileId(state, *table);
    if (profile.empty()) return false;
    if (kiki::native::artwork::venomTopper(profile)) return true;
    const kiki::native::playfield_bundles::OverlayProvider provider(
        &kiki::native::playfield_bundles::applicationProvider(),
        (std::filesystem::path(state->paths.dataRoot) / L"playfield-layouts")
            .wstring());
    return kiki::native::topper_export::topperOverlayAvailable(provider,
                                                               profile);
}

std::wstring vpxSettingsIniPath(AppState *state) {
    wchar_t appData[32768]{};
    GetEnvironmentVariableW(L"APPDATA", appData,
                            static_cast<DWORD>(std::size(appData)));
    const std::wstring directory =
        kiki::native::log_locations::vpxPreferencesDirectory(
            kiki::native::directoryOf(
                state->setupSelections.selectedVpxExecutable),
            appData,
            [](const std::wstring &p) { return kiki::native::regularFile(p); });
    return directory.empty()
        ? std::wstring()
        : kiki::native::joinPath(directory, L"VPinballX.ini");
}

/* "Topper: On" means the next launch actually shows something: the choice
 * is not off, VPX's topper window is enabled, and a source exists — an
 * installed download, or the game's Kiki topper with its toggle effective. */
void refreshSelectedTopperState(AppState *state) {
    if (!state) return;
    const auto *table = selectedSimpleTable(state);
    const std::wstring tableFile =
        table ? selectedTableFile(state, *table) : std::wstring();
    bool on = false;
    if (!tableFile.empty()) {
        const auto *selection = table ? gameSelection(state, *table, false)
                                      : nullptr;
        const std::wstring source =
            selection ? selection->topperSource : std::wstring();
        bool hasDownload =
            kiki::native::backglass::topperInstalled(tableFile) ||
            kiki::native::backglass::topperImageInstalled(tableFile);
        // The live sidecar suppresses competing media for this session.
        // Its original references still represent the saved topper choice.
        const auto &lease = state->managedVpxLease;
        if (!hasDownload && !lease.tableIni.empty() &&
            _wcsicmp(kiki::native::managed_vpx::existingTableSidecar(tableFile).c_str(),
                     lease.tableIni.c_str()) == 0) {
            for (const auto *key : {L"TopperImage", L"TopperVideo"}) {
                const auto value = kiki::native::maintenance::readIniValue(
                    lease.originalCopy, L"Plugin.Kiki", key);
                if (value.empty()) continue;
                const auto path = std::filesystem::path(lease.tableIni).parent_path() / value;
                hasDownload = hasDownload || kiki::native::regularFile(path.wstring());
            }
        }
        const bool photosReady = !kiki::native::artwork::needsDndTopperPhotos(
            selectedTableProfileId(state, *table)) || state->artworkInstalled.dndTopper;
        const bool hasFrame = !kiki::native::artwork::venomTopper(selectedTableProfileId(state, *table)) ||
            kiki::native::backglass::topperImageInstalled(tableFile);
        const bool kikiReady = photosReady && hasFrame && selectedKikiLedTopper(state) &&
            kiki::native::rom_launch::effectiveRuntimeOption(
                state->workbench, selection,
                kiki::native::rom_launch::RuntimeOption::Topper);
        const std::wstring ini = vpxSettingsIniPath(state);
        on = source != L"off" && !ini.empty() &&
             kiki::native::vpxsetup::topperWindowEnabled(ini) &&
             (hasDownload || kikiReady) &&
             (photosReady || (source != L"kiki" && source != L"led"));
        if (table->integration == TableIntegration::PinFusion)
            on = on && kiki::native::pinfusion::topperRendererAvailable(
                state->setupSelections.selectedVpxExecutable,
                kiki::native::managed_vpx::existingTableSidecar(tableFile), ini);
    }
    if (table && tableFile.empty()) {
        const auto profile = selectedTableProfileId(state, *table);
        const auto *selection = gameSelection(state, *table, false);
        const bool photos = (kiki::native::artwork::needsDndTopperPhotos(profile) && state->artworkInstalled.dndTopper) ||
            (kiki::native::artwork::venomTopper(profile) && kiki::native::regularFile(
                (std::filesystem::path(state->paths.dataRoot) / L"assets/venom_topper/frame.png").wstring()));
        on = photos && kiki::native::rom_launch::effectiveRuntimeOption(
            state->workbench, selection, kiki::native::rom_launch::RuntimeOption::Topper);
    }
    state->topperKnown = true;
    state->selectedTopperOn = on;
    if (HWND button = GetDlgItem(state->window, kMaintainTopper)) {
        SetWindowTextW(button, on ? L"Topper: On" : L"Topper: Off");
        InvalidateRect(button, nullptr, TRUE);
    }
}

/* VPX's own [Topper] window must be enabled for any topper to show; this
 * turns it on when off, reporting either way. No runtime setting moves. */
void ensureVpxTopperWindowOn(AppState *state) {
    const std::wstring ini = vpxSettingsIniPath(state);
    if (ini.empty() || kiki::native::vpxsetup::topperWindowEnabled(ini))
        return;
    std::wstring error;
    if (kiki::native::vpxsetup::enableTopperWindow(ini, &error))
        appendStatus(state,
                     L"Turned on VPX's topper window for the next launch.");
    else
        appendStatus(state, L"VPX's topper window stayed off: " + error);
}

/* The one-click activation behind "Use the Kiki topper": records the
 * per-game choice, tells the game a topper is fitted, and turns on VPX's
 * topper window so nothing stays invisibly disabled. This is the ONLY
 * topper path that touches a runtime setting: downloaded videos and images
 * play without any fitment change or game restart. */
void activateSelectedKikiTopper(AppState *state) {
    const auto *table = selectedSimpleTable(state);
    if (!table) return;
    auto *selection = gameSelection(state, *table, true);
    selection->topperSource = L"kiki";
    kiki::native::workbench::setRuntimeOverride(
        &selection->runtimeOverrides,
        kiki::native::workbench::RuntimeToggle::Topper, 1);
    std::wstring error;
    if (!kiki::native::workbench::saveSettings(state->paths, state->workbench,
                                               &error)) {
        appendStatus(state, L"Topper choice was not saved: " + error);
        return;
    }
    state->settings.runtimeOptions =
        kiki::native::rom_launch::effectiveRuntimeOptions(
            state->workbench,
            kiki::native::workbench::findGameSelection(
                state->workbench, selection->identity));
    const bool romOnly = selectedTableFile(state, *table).empty();
    if (!romOnly) ensureVpxTopperWindowOn(state);
    if (kiki::native::artwork::needsDndTopperPhotos(selectedTableProfileId(state, *table)))
        requestDndTopperArtwork(state, false);
    else if (kiki::native::artwork::venomTopper(selectedTableProfileId(state, *table)))
        requestVenomTopperArtwork(state);
    refreshSelectedTopperState(state);
}

std::wstring selectedTopperSourceForMenu(AppState *state) {
    const auto *table = selectedSimpleTable(state);
    const auto *selection =
        table ? gameSelection(state, *table, false) : nullptr;
    const std::wstring source =
        selection ? selection->topperSource : std::wstring();
    return source == L"led" ? L"kiki" : source;
}

void setSelectedTopperSource(AppState *state, const std::wstring &source) {
    if (source == L"kiki") {
        /* Choosing the Kiki topper also turns its machinery on. */
        activateSelectedKikiTopper(state);
        return;
    }
    const auto *table = selectedSimpleTable(state);
    if (!table) return;
    auto *selection = gameSelection(state, *table, true);
    const auto file = selectedTableFile(state, *table);
    selection->topperSource = source == L"video" &&
        kiki::native::backglass::staticTopperImageInstalled(file) &&
        (selection->topperSource == L"image" ||
         !kiki::native::backglass::topperInstalled(file)) ? L"image" : source;
    std::wstring error;
    if (!kiki::native::workbench::saveSettings(state->paths, state->workbench,
                                               &error)) {
        appendStatus(state, L"Topper choice was not saved: " + error);
        return;
    }
    appendStatus(state, source == L"off"
        ? L"Topper is off for this game."
        : source == L"video"
            ? L"Topper shows the installed download for this game."
            : L"Topper choice is automatic for this game.");
    refreshSelectedTopperState(state);
    if (source.empty()) downloadEnabledTopperArtwork(state);
}

}  // namespace kiki::gadget_app
