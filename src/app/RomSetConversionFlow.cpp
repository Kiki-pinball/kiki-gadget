#include "modules/runtime/loading/MachineLibraryNames.h"
#include "KikiGadgetOperations.h"
#include "vpx/VpxRuntimeChoice.h"
#include "modules/game_import/extraction/RomSetConversion.h"
#include "modules/game_import/archive/rom_set/RomSet.h"
#include "modules/game_import/stern_download_window/SternDownloadWindow.h"
#include "modules/runtime/launch/RomSetSidecar.h"

#include <algorithm>
#include <set>

namespace kiki::gadget_app {
namespace {
bool conversionBusy(AppState *state) {
    return state->runtime->running() || state->remoteSession.running() || state->managedVpxProcess ||
        state->romStart.busy() || (state->vpxSaveSnapshot.busy() || state->vpxLaunchPreparation.busy()) || state->extractionRunning.load() ||
        state->updateWorkRunning.load() || state->vpxSetupRunning.load() ||
        kiki::native::stern_download_window::sternDownloadInProgress();
}

bool selectConvertedRoot(AppState *state, const std::wstring &oldRoot, const std::wstring &newRoot) {
    const auto old = kiki::native::inspect::inspectRoot(oldRoot);
    std::set<std::wstring> sidecars;
    for (const auto &table : state->tables) {
        if (table.integration != TableIntegration::Kiki ||
            (!samePath(selectedRomRoot(state, table), oldRoot) &&
             std::none_of(table.extractedRomRoots.begin(), table.extractedRomRoots.end(),
                          [&](const auto &root) { return samePath(root, oldRoot); }))) continue;
        for (const auto &file : table.tableFiles) {
            const auto sidecar = kiki::native::managed_vpx::existingTableSidecar(file);
            if (!sidecar.empty()) sidecars.insert(sidecar);
        }
    }
    for (const auto &sidecar : sidecars) {
        std::wstring error;
        if (!kiki::native::rom_set_selection::updateSidecar(sidecar, oldRoot,
                (fs::path(oldRoot) / kiki::native::wide(old.runtime.gameBinary)).wstring(), newRoot, &error)) {
            kiki::native::notice::show(state->window, (L"The ROM set is verified and retained, but table settings could not be updated. Retry the selection after resolving this error:\r\n\r\n" + error).c_str(),
                                      L"Conversion selection needs attention", MB_OK | MB_ICONWARNING);
            return false;
        }
    }
    const auto previous = state->workbench;
    for (auto &selection : state->workbench.gameSelections)
        if (samePath(selection.romRoot, oldRoot)) selection.romRoot = newRoot;
    for (const auto &table : state->tables)
        if (samePath(selectedRomRoot(state, table), oldRoot))
            gameSelection(state, table, true)->romRoot = newRoot;
    std::wstring error;
    if (!kiki::native::workbench::saveSettings(state->paths, state->workbench, &error)) {
        state->workbench = previous;
        kiki::native::notice::show(state->window, (L"The verified ROM set was created, but its selection could not be saved. Choose ROM to select it after restarting.\r\n\r\n" + error).c_str(),
                                  L"ROM set selection needs attention", MB_OK | MB_ICONWARNING);
        return false;
    }
    forgetInspectedRoots(state);
    refreshGameRoots(state);
    refreshSimpleTables(state);
    refreshSimpleSelection(state);
    return true;
}
void convertFromImage(AppState *state, const std::wstring &root, const std::wstring &image) {
    if (state->extractionRunning.exchange(true)) return;
    if (state->extractionWorker.joinable()) state->extractionWorker.join();
    state->extractionCancel.store(false);
    state->extractionInstallsRomSet = true;
    showExtractionProgress(state, true);
    const HWND window = state->window;
    auto *cancel = &state->extractionCancel;
    state->extractionWorker = std::thread([root, image, window, cancel] {
        auto result = std::make_unique<ExtractionWorkResult>();
        result->conversion = true;
        result->originalRoot = root;
        kiki::native::rom_set_install::Result converted;
        result->ok = kiki::native::rom_set_install::convertInstallation(root, image, &converted, &result->error,
            [window, cancel](const kiki::native::extract::Progress &progress) {
                if (cancel->load()) return false;
                auto *copy = new kiki::native::extract::Progress(progress);
                if (!PostMessageW(window, kExtractionProgressMessage, 0, reinterpret_cast<LPARAM>(copy))) {
                    delete copy;
                    return false;
                }
                return !cancel->load();
            });
        result->destination = converted.setPath;
        result->cancelled = cancel->load();
        if (PostMessageW(window, kExtractionFinishedMessage, 0, reinterpret_cast<LPARAM>(result.get())))
            result.release();
    });
}

}

bool romSetRuntimeReady(AppState *state, bool extended, kiki::native::RuntimeProbe *checked) {
    const auto probe = kiki::native::probeRuntime(state->paths, state->setupSelections.selectedRuntimeLibrary,
                                                 state->setupSelections.selectedVpxExecutable);
    const auto plugin = kiki::native::machine_libraries::pluginPath(
        fs::path(state->setupSelections.selectedVpxExecutable).parent_path() / L"plugins/kiki");
    HMODULE module = LoadLibraryExW(plugin.c_str(), nullptr, DONT_RESOLVE_DLL_REFERENCES);
    const bool pluginReady = module && GetProcAddress(module, extended ? "KikiRomSetsV2" : "KikiRomSetsV1");
    if (module) FreeLibrary(module);
    if (probe.ready && (extended ? probe.extendedRomSets : probe.spike2RomSets) && pluginReady) {
        if (checked) *checked = probe;
        return true;
    }
    kiki::native::notice::show(state->window,
        extended ? L"Update the Kiki runtime and VPX plugin to use this ROM set. Your ROM set and saves are unchanged."
               : L"Update the installed Kiki runtime and VPX plugin to a release supporting ROM sets before installing or converting games. Your existing folders and saves are unchanged.",
        L"ROM-set support is not installed", MB_OK | MB_ICONINFORMATION);
    return false;
}

void convertNextLegacyGame(AppState *state) {
    if (state->conversionQueue.empty()) return;
    if (conversionBusy(state) || !romSetRuntimeReady(state)) {
        state->conversionQueue.clear();
        return;
    }
    const std::wstring root = state->conversionQueue.front();
    const auto report = kiki::native::inspect::inspectRoot(root);
    std::vector<kiki::native::choice::Item> sources{
        {1, L"Use a file on this PC", L"Choose the matching RAW image or ZIP download."},
        {3, L"Download from Stern", L"Get the matching original image inside Gadget."}};
    if (state->sharedAccess)
        sources.push_back({2, L"Download from Google Drive", L"Find the matching release inside Gadget."});
    const int source = kiki::native::choice::show(state->window,
        L"Convert to a ROM set", L"Choose the original SD-card image",
        kiki::native::wide(report.identity.gameId) + L" " + kiki::native::wide(report.identity.version) +
        L"\r\n\r\nConversion uses the matching original image to preserve all Linux files and metadata. "
        L"Your extracted game and saves will be kept. You can cancel and keep playing them.",
        sources,
        1, dialogTheme(state));
    if (source == 1) {
        const auto image = choosePath(state->window, false,
            L"Select the matching original Stern SD-card image (RAW or ZIP)", PathPicker{});
        if (image.empty()) { state->conversionQueue.clear(); return; }
        convertFromImage(state, root, image);
    } else if (source == 2 || source == 3) {
        kiki::native::stern_download_window::SternDownloadContext context;
        context.launchpadPalette = state->workbench.launchpadPalette;
        context.paths = &state->paths;
        context.runtimeLibraryPath = state->probe.path;
        context.libraryRoot = state->paths.cacheDirectory;
        context.matchingGameDirectory = kiki::native::wide(report.identity.titleDirectory);
        context.matchingVersion = kiki::native::wide(report.identity.version);
        context.preferKikiDrive = source == 2;
        // Closing or retargeting downloads abandons this queue without blocking play.
        const auto queue = state->conversionQueue;
        state->conversionQueue.clear();
        context.reportStatus = [state](const auto &text) { appendStatus(state, text); };
        context.onArchiveReady = [state, root, queue](const std::wstring &image,
                const std::wstring &, const std::wstring &) {
            if (conversionBusy(state)) {
                appendStatus(state, L"Image ready. Finish the running game or installation, then choose Convert with this image in Downloads.");
                return false;
            }
            if (!romSetRuntimeReady(state)) return false;
            state->conversionQueue = queue;
            convertFromImage(state, root, image);
            return true;
        };
        kiki::native::stern_download_window::showSternDownloadWindow(
            state->window, GetModuleHandleW(nullptr), context);
    } else state->conversionQueue.clear();
}

void finishRomSetConversion(AppState *state, const ExtractionWorkResult &result) {
    if (!result.ok) {
        state->log.write(L"Conversion stopped: " + result.error);
        const auto message = result.error + L"\r\n\r\nThe original installation and saves are unchanged. Retry with the matching image, or cancel to resume later.";
        if (!result.cancelled && kiki::native::notice::show(state->window, message.c_str(),
                L"Conversion needs attention", MB_RETRYCANCEL | MB_ICONWARNING) == IDRETRY) {
            convertNextLegacyGame(state);
            return;
        }
        state->conversionQueue.clear();
        return;
    }
    if (!selectConvertedRoot(state, result.originalRoot, result.destination)) {
        state->conversionQueue.clear();
        return;
    }
    state->log.write(L"Converted and verified: " + result.destination + L"; original retained at " + result.originalRoot);
    if (!state->conversionQueue.empty()) state->conversionQueue.erase(state->conversionQueue.begin());
    if (!state->conversionQueue.empty()) convertNextLegacyGame(state);
    else kiki::native::notice::show(state->window,
        L"Conversion is complete. The verified ROM set is selected, and the old folder and saves are retained. You can now launch the game.",
        L"Conversion complete", MB_OK | MB_ICONINFORMATION);
}

void convertLegacyLibrary(AppState *state) {
    if (conversionBusy(state)) {
        kiki::native::notice::show(state->window, L"Close running games and finish downloads, updates or installations before converting the library.",
                                  L"Library is in use", MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (!romSetRuntimeReady(state)) return;
    std::set<std::wstring> seen;
    state->conversionQueue.clear();
    for (const auto &table : state->tables) {
        if (table.integration != TableIntegration::Kiki) continue;
        auto roots = table.extractedRomRoots;
        const auto selected = selectedRomRoot(state, table);
        if (!selected.empty()) roots.push_back(selected);
        for (const auto &root : roots) {
            if (!kiki::native::directoryExists(root) || !seen.insert(lowercase(root)).second) continue;
            const auto report = kiki::native::inspect::inspectRoot(root);
            std::string name;
            if (report.runtime.platform != "spike2" ||
                !kiki::native::rom_set::setNameForGame(report.identity.titleDirectory, report.identity.version, &name)) continue;
            const auto set = (fs::path(root).parent_path() / (kiki::native::wide(name) + L".zip")).wstring();
            if (!kiki::native::regularFile(set)) state->conversionQueue.push_back(root);
        }
    }
    if (state->conversionQueue.empty()) {
        kiki::native::notice::show(state->window, L"No old Spike 2 installations need conversion in this library.",
                                  L"Library conversion", MB_OK | MB_ICONINFORMATION);
        return;
    }
    convertNextLegacyGame(state);
}

bool ensureRomSetForLaunch(AppState *state, const std::wstring &root,
                           kiki::native::RuntimeProbe *checked) {
    if (checked) *checked = {};
    if (state->extractionRunning.load()) return false;
    // Only a ZIP needs the ROM-set capability check. No SIDX, loader or
    // extracted game inspection is needed to choose the plugin marker.
    if (kiki::native::directoryExists(root)) return true;
    std::uint8_t elfClass = 0;
    return !kiki::native::rom_set::inspectRomSet(root, nullptr, nullptr, &elfClass) ||
           romSetRuntimeReady(state, elfClass == 2, checked);
}

}  // namespace kiki::gadget_app
