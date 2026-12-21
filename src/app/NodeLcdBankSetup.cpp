#include "modules/runtime/loading/MachineLibraryNames.h"
#include "KikiGadgetOperations.h"
#include "modules/vpx/setup/VpxSetup.h"
#include "modules/game_library/node_lcd_bank/NodeLcdBank.h"
#include "modules/game_library/paths/NearbyFolder.h"

namespace kiki::gadget_app {
bool prepareNodeLcdBank(AppState *state, const std::wstring &profile,
    const std::wstring &table, NodeLcdSetup reason, std::function<void()> continuation) {
    namespace bank = kiki::native::node_lcd_bank;
    using namespace kiki::native;
    if (reason == NodeLcdSetup::RunRom) state->settings.nodeLcdBankPath.clear();
    if (!bank::supports(profile)) return true;
    if (state->nodeLcdRunning.load()) return false;
    const auto key = profile + L"|" + table + L"|" + std::to_wstring(static_cast<int>(reason));
    namespace fs = std::filesystem;
    const auto plugin = fs::path(vpxsetup::pluginDirectory(state->setupSelections.selectedVpxExecutable));
    auto emulator = fs::path(state->settings.runtimePath);
    if (emulator.empty() || reason == NodeLcdSetup::Table) emulator = machine_libraries::engineInDirectory(plugin);
    if (!machine_libraries::usesPlatformCpu(emulator))
        emulator = machine_libraries::engineInDirectory(emulator.parent_path());
    const bool capable = reason == NodeLcdSetup::Extraction || bank::supportsFullBank(emulator);
    const auto selected = bank::resolve(state->paths.dataRoot, profile, table, capable);
    const bool canContinue = selected.error.empty() || reason != NodeLcdSetup::Table;
    const auto useSelection = [&]() {
        if (!selected.path.empty()) {
            if (reason == NodeLcdSetup::RunRom) state->settings.nodeLcdBankPath = selected.path;
            if (reason == NodeLcdSetup::Table) {
                std::wstring error;
                if (!bank::configureTable(table, selected.path, &error)) {
                    state->log.write(L"[node-lcd] " + error);
                    notice::show(state->window, error.c_str(), L"TV settings need attention", MB_OK | MB_ICONWARNING);
                    return false;
                }
            }
        }
        return canContinue;
    };
    if (!capable) {
        // No explicit bank means no dependency on that optional display.
        // An adjacent full bank on an older runtime is safe to leave unused.
        if (!selected.error.empty() && selected.setting.empty()) return true;
        if (!canContinue) notice::show(state->window, selected.error.c_str(), L"TV settings need attention", MB_OK | MB_ICONWARNING);
        return useSelection();
    }
    // Artwork must not gate import, Run ROM, or a table with no configured bank.
    if (selected.action == bank::Action::Fetch && selected.error.empty()) return true;
    const bool cacheOnly = selected.action == bank::Action::Keep;
    if (state->nodeLcdSkipped.count(key) || (cacheOnly &&
        (state->nodeLcdSkipped.count(key + L"|cache") ||
         !bank::needsCache(state->paths.dataRoot, selected.path)))) return useSelection();
    const bool canDownload = state->sharedAccess && bank::driveFileId[0];
    if (!canDownload && selected.action == bank::Action::InspectOld) return useSelection();
    int picked = 1;
    if (state->nodeLcdSkipped.erase(key + L"|import")) picked = 2;
    else if (!cacheOnly && !canDownload && selected.action != bank::Action::InspectFull)
        picked = choice::show(state->window, L"Batman '66 TV", L"Repair TV images",
            selected.error, {{2, L"Import local ZIP", L"Choose a TV image bank"},
                             {3, L"Not now", L"Keep your current setting"}}, 2, dialogTheme(state));
    else if (selected.action == bank::Action::Repair)
        picked = choice::show(state->window, L"Batman '66 TV", L"Repair TV images",
            selected.error + L"\r\nDownload or import replaces only that bank setting.",
            {{1, L"Use Villain Vision", L"Reuse verified images or download 207 MB from Google Drive"},
             {2, L"Import downloaded ZIP", L"Use VillainVision-Flash-Kiki.zip"},
             {3, L"Not now", L"Keep your current setting"}}, 1, dialogTheme(state));
    std::wstring archive;
    if (picked == 2) {
        archive = choosePath(state->window, false, L"Choose the Batman '66 Villain Vision bank ZIP",
            {nearby::shellDownloadsFolder(), L"Villain Vision bank", L"*.zip"});
        if (archive.empty()) picked = 3;
    }
    if (picked != 1 && picked != 2) { state->nodeLcdSkipped.insert(key); return useSelection(); }
    if (state->nodeLcdWorker.joinable()) state->nodeLcdWorker.join();
    if (cacheOnly) state->nodeLcdSkipped.insert(key + L"|cache");
    state->nodeLcdCancel.store(false);
    state->nodeLcdRunning.store(true);
    state->nodeLcdRequestKey = key;
    state->nodeLcdContinuation = [state, key, table, reason, profile, continuation] {
        if (state->nodeLcdSkipped.count(key + L"|import") &&
            !prepareNodeLcdBank(state, profile, table, reason, continuation)) return;
        if (continuation) continuation();
    };
    auto ready = std::make_shared<std::wstring>();
    state->nodeLcdInstalled = [state, table, key, selected, ready, reason, plugin] {
        if (ready->empty()) {
            state->nodeLcdSkipped.insert(key);
            appendStatus(state, L"Keeping your custom TV images.");
            return;
        }
        appendStatus(state, L"Villain Vision images are ready for offline use.");
        if (table.empty()) return;
        // A separate Run ROM runtime may have newer features than VPX.
        if (reason == NodeLcdSetup::RunRom && !bank::supportsFullBank(machine_libraries::engineInDirectory(plugin))) {
            state->nodeLcdSkipped.insert(key);
            return;
        }
        std::wstring error;
        if (!bank::activate(table, selected, *ready, &error)) {
            state->nodeLcdSkipped.insert(key);
            notice::show(state->window, error.c_str(), L"TV setting could not be repaired", MB_OK | MB_ICONWARNING);
        }
    };
    if (!state->nodeLcdProgress.show(GetModuleHandleW(nullptr), state->window,
        cacheOnly ? L"Batman '66 Villain Vision cache" : L"Batman '66 TV images", state->workbench.launchpadPalette, [state] {
            state->nodeLcdCancel.store(true);
            state->nodeLcdProgress.disableCancel();
            state->nodeLcdProgress.setStatus(L"Cancelling", L"Keeping your current TV settings.");
        })) {
        state->nodeLcdRunning.store(false);
        state->nodeLcdContinuation = {};
        state->nodeLcdInstalled = {};
        state->nodeLcdSkipped.insert(key);
        return useSelection();
    }
    if (cacheOnly) state->nodeLcdProgress.setStatus(L"Building the Villain Vision cache",
        L"One-time setup for 3,325 TV images");
    const auto data = state->paths.dataRoot;
    const HWND window = state->window;
    state->nodeLcdWorker = std::thread([state, data, archive, window, selected, ready] {
        auto result = std::make_unique<ArtworkWorkResult>();
        auto last = GetTickCount64();
        std::wstring phase;
        const auto progress = [&](const std::wstring &message, unsigned percent) {
            if (state->nodeLcdCancel.load()) return false;
            const auto now = GetTickCount64();
            if (phase != message || now - last >= 200 || percent == 100) {
                auto update = std::make_unique<ArtworkWorkResult>();
                update->message = message; update->percent = percent;
                if (PostMessageW(window, kNodeLcdProgressMessage, 0, reinterpret_cast<LPARAM>(update.get()))) update.release();
                last = now; phase = message;
            }
            return true;
        };
        try {
            result->ok = bank::ensure(data, selected, archive, ready.get(), &result->message, progress);
        } catch (const std::exception &) { result->message = L"The TV images could not be installed."; }
        if (result->ok && !ready->empty() && !state->nodeLcdCancel.load()) {
            try {
                if (bank::needsCache(data, *ready) && !bank::prepareCache(data, *ready, progress))
                    state->log.write(L"[node-lcd] Cache unavailable. Using original TV images.");
            } catch (const std::exception &) {
                state->log.write(L"[node-lcd] Cache preparation failed. Using original TV images.");
            }
        }
        // Keep a user's imported ZIP. Downloaded archives are managed by the installer.
        if (PostMessageW(window, kNodeLcdFinishedMessage, 0, reinterpret_cast<LPARAM>(result.get()))) result.release();
    });
    return false;
}

void finishNodeLcdBank(AppState *state, std::unique_ptr<ArtworkWorkResult> result) {
    if (state->nodeLcdWorker.joinable()) state->nodeLcdWorker.join();
    state->nodeLcdRunning.store(false);
    state->nodeLcdProgress.close();
    auto continuation = std::move(state->nodeLcdContinuation);
    state->nodeLcdContinuation = {};
    auto installed = std::move(state->nodeLcdInstalled);
    state->nodeLcdInstalled = {};
    if (result && result->ok) {
        if (installed) installed();
    }
    else {
        state->nodeLcdSkipped.insert(state->nodeLcdRequestKey);
        if (!state->nodeLcdCancel.load()) {
            const auto error = result ? result->message : L"The TV images could not be installed.";
            state->log.write(L"[node-lcd] " + error);
            const int picked = kiki::native::choice::show(state->window, L"Batman '66 TV",
                L"Could not update Villain Vision", error,
                {{1, L"Keep current settings", L"Retry next time you start Gadget"},
                 {2, L"Import downloaded ZIP", L"Use VillainVision-Flash-Kiki.zip offline"}},
                 1, dialogTheme(state));
            if (picked == 2) {
                state->nodeLcdSkipped.erase(state->nodeLcdRequestKey);
                state->nodeLcdSkipped.insert(state->nodeLcdRequestKey + L"|import");
            }
        }
    }
    if (continuation) continuation();
}

bool prepareNodeLcdTable(AppState *state, const std::wstring &tableFile) {
    const auto *table = selectedSimpleTable(state);
    if (!table || tableFile.empty() || table->integration != TableIntegration::Kiki) return true;
    const auto profile = selectedTableProfileId(state, *table);
    return prepareNodeLcdBank(state, profile, tableFile, NodeLcdSetup::Table,
        [state, profile, tableFile] { prepareNodeLcdBank(state, profile, tableFile, NodeLcdSetup::Table); });
}
}
