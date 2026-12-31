#include "KikiGadgetOperations.h"
#include "../modules/game_import/images/CardSupport.h"
#include "../modules/game_import/extraction/RomSetInstallation.h"
#include "../modules/game_import/archive/rom_set/RomSet.h"
#include "../modules/game_import/extraction/RomSetStage.h"
#include "../modules/game_import/game_download_window/GameDownloadWindow.h"
#include "../modules/game_library/discovery/GameDiscovery.h"
#include "../modules/game_library/paths/NearbyFolder.h"
#include "../modules/runtime/host/RuntimeHost.h"
#include "modules/game_library/node_lcd_bank/NodeLcdBank.h"
#include "modules/workspace/tooling/PackagePresentation.h"
#include "modules/runtime/packages/SystemDefinitions.h"

#include <algorithm>

namespace kiki::gadget_app {

void completeImportSuccess(AppState *state,
                           const std::wstring &publishedDestination) {
    const bool registerStandalone =
        state->pendingImportCreatesStandaloneLibraryItem;
    const std::wstring requestedDashboardName =
        state->pendingImportDashboardName;
    const std::wstring tableDirectory =
        state->pendingImportTableDirectory;
    std::wstring destination = publishedDestination;
    // The verified root is registered per game below. Keep the user's library location.
    state->pendingImportSource.clear();
    state->pendingImportDestination.clear();
    state->pendingImportKey.clear();
    state->pendingImportTableDirectory.clear();
    state->pendingImportDashboardName.clear();
    state->pendingImportCreatesStandaloneLibraryItem = false;
    refreshGameRoots(state);
    auto root = kiki::native::inspect::inspectForImport(destination);
    // Only native packages use a provisional folder. A verified ROM set
    // already has its final filename.
    if (!tableDirectory.empty() && root.kind == "native_system" &&
        root.layoutStatus == "complete" &&
        !root.identity.gameId.empty() && !root.identity.version.empty()) {
        const std::wstring expectedLeaf =
            lowercase(kiki::native::wide(root.identity.gameId)) + L"-" +
            kiki::native::wide(root.identity.version);
        const fs::path current(destination);
        if (current.filename().wstring() != expectedLeaf) {
            const std::wstring renamed =
                (current.parent_path() / expectedLeaf).wstring();
            if (GetFileAttributesW(renamed.c_str()) ==
                    INVALID_FILE_ATTRIBUTES &&
                MoveFileExW(destination.c_str(), renamed.c_str(),
                            MOVEFILE_WRITE_THROUGH)) {
                destination = renamed;
                root = kiki::native::inspect::inspectForImport(destination);
            }
        }
    }
    if (const auto catalog = kiki::native::systems::definitions()->catalog;
        catalog && root.kind == "native_system" && root.layoutStatus == "complete" &&
        root.identity.gameId == catalog->get("gameId")) {
        std::wstring presentationError;
        if (!kiki::native::playfield_bundles::installPackagePresentation(
                root.path, state->paths.dataRoot, catalog->get("model"), &presentationError)) {
            state->log.write(presentationError);
            appendStatus(state, presentationError);
        }
    }
    if (!kiki::native::rom_launch::extractedRootCanRun(root)) {
        const auto reason = kiki::native::inspect::importProblem(root);
        state->log.write(L"Game registration failed: " + reason);
        kiki::native::notice::show(
            state->window,
            (reason + L"\r\n\r\nThe files were kept in:\r\n" + destination).c_str(),
            L"Game could not be added", MB_OK | MB_ICONWARNING);
        return;
    }
    const auto libraryDirectory = registerStandalone && tableDirectory.empty()
        ? root.path : tableDirectory;
    if (libraryDirectory.empty()) return;

    const auto before = state->workbench;
    if (registerStandalone) {
        std::error_code folderError;
        fs::create_directories(libraryDirectory, folderError);
        if (folderError) {
            appendStatus(state, L"The game was installed at " + root.path +
                L", but its table folder could not be created: " + libraryDirectory);
            return;
        }
        // Use the same profile or title as the library scan for the selection key.
        std::vector<native::TableEntry> entries;
        try {
            entries = native::discoverRegisteredTables({libraryDirectory});
        } catch (const std::exception &error) {
            state->log.write(L"Game discovery failed: " + native::wide(error.what()));
        }
        if (entries.size() != 1 || gameSelectionIdentity(entries.front()).name.empty()) {
            native::notice::show(state->window,
                (L"The library entry could not be identified. The installed files remain at\r\n" + root.path).c_str(),
                L"Game could not be added", MB_OK | MB_ICONWARNING);
            return;
        }
        gameSelection(state, entries.front(), true)->romRoot = root.path;
    } else {
        // A rescan will see both installations. Preserve the old implicit choice
        // even when the new ROM is rejected or the user declines the switch.
        const auto prior = std::find_if(state->tables.begin(), state->tables.end(),
            [&](const auto &table) { return samePath(table.directory, libraryDirectory); });
        if (prior != state->tables.end() && prior->extractedRomRoots.size() == 1) {
            const auto *saved = gameSelection(state, *prior, false);
            const auto current = selectedRomRoot(state, *prior);
            if ((!saved || saved->romRoot.empty()) && !current.empty() && !samePath(current, root.path))
                gameSelection(state, *prior, true)->romRoot = current;
        }
    }

    // registerTableDirectory saves immediately. Stage the directory, display
    // name and selection together, including imports into a registered folder.
    native::workbench::addTableDirectory(&state->workbench, libraryDirectory);
    if (!requestedDashboardName.empty())
        kiki::launchpad::dashboard::setDisplayName(
            &state->workbench.dashboardPreferences, libraryDirectory,
            requestedDashboardName);
    std::wstring error;
    if (!native::workbench::saveSettings(state->paths, state->workbench, &error)) {
        state->workbench = before;
        // The settings writer may already have persisted some of the fields.
        std::wstring restoreError;
        if (!native::workbench::saveSettings(state->paths, state->workbench, &restoreError))
            error += L"\r\nThe previous settings could not be restored on disk. " + restoreError;
        state->log.write(L"Game registration could not be saved: " + error);
        native::notice::show(state->window,
            (L"The library changes could not be saved.\r\n" + error +
             L"\r\n\r\nThe installed files remain at\r\n" + root.path).c_str(),
            L"Game registration failed", MB_OK | MB_ICONWARNING);
        return;
    }
    refreshSimpleTables(state, [state, libraryDirectory, root, registerStandalone] {
        if (!selectTableDirectory(state, libraryDirectory)) return;
        if (!registerStandalone) {
            offerImportedRomVersion(state, libraryDirectory, root);
            highlightVpxNextStep(state);
            return;
        }
        if (root.kind != "native_system") highlightVpxNextStep(state);
        native::notice::show(
            state->window,
            root.kind == "native_system"
                ? L"The game and its native engine were verified and added to your dashboard. Choose Run ROM to open its displays and toolkit. No VPX table is needed."
                : L"The game was added to your dashboard. Choose Install a VPX table on the game card to download or select its playfield.",
            L"Game added", MB_OK | MB_ICONINFORMATION);
    }, libraryDirectory);
    selectTableDirectory(state, libraryDirectory);
}

namespace {

// A failed or cancelled import leaves no game root behind, so fold the empty
// workspace scaffold (images, kiki, table folder) back up. Folders with any
// content — an existing table, other landed versions — survive because
// RemoveDirectoryW refuses non-empty directories.
void removeEmptyImportScaffold(const std::wstring &destination) {
    fs::path step = fs::path(destination).parent_path();
    for (int depth = 0; depth < 3 && !step.empty(); ++depth) {
        if (!RemoveDirectoryW(step.wstring().c_str())) break;
        step = step.parent_path();
    }
}

bool extractionNeedsKey(const std::wstring &) { return false; }

}  // namespace

// Only an expansion created by this import may live through the key dialog.
// Cancelling, closing, or completing a retry releases it automatically.
struct PendingCard : kiki::native::rom_set_install::stage::TemporaryImage {};
static void applyImportWithCard(AppState *, bool, std::shared_ptr<PendingCard>, std::wstring librarySource = {});

void finishExtractionWork(AppState *state,
                          std::unique_ptr<ExtractionWorkResult> result) {
    if (state->extractionWorker.joinable()) state->extractionWorker.join();
    state->extractionRunning.store(false);
    closeExtractionProgress(state);
    if (result && result->conversion) {
        finishRomSetConversion(state, *result);
        return;
    }
    if (result && result->ok) {
        state->log.write(L"Installation completed: " + result->destination);
        const auto root = kiki::native::inspect::inspectRoot(result->destination);
        const auto profile = kiki::native::node_lcd_bank::profileForImage(root.identity.gameId, root.identity.version);
        const auto destination = result->destination;
        if (!prepareNodeLcdBank(state, profile, {}, NodeLcdSetup::Extraction,
            [state, destination] { completeImportSuccess(state, destination); })) return;
        completeImportSuccess(state, result->destination);
        return;
    }
    const bool cancelled = result && result->cancelled;
    const std::wstring error = result && !result->error.empty()
        ? result->error
        : cancelled ? L"Installation was cancelled safely."
                    : L"Installation failed without an error description.";
    state->log.write(L"Installation failed: " + error);
    if (result && result->supportUnavailable && !cancelled) {
        const int choice = native::choice::show(state->window, L"VPMU SPIKE 2 support",
            L"Could not prepare SPIKE 2 system files", error,
            {{1, L"Retry", L"Check for local support and retry the download."},
             {2, L"Choose ZIP", L"Use a complete Kiki SPIKE 2 ZIP from any compatible game."}},
            1, dialogTheme(state));
        if (choice == 1) { applyImportWithCard(state, true, {}); return; }
        if (choice == 2) {
            const auto file = choosePath(state->window, false, L"Choose a Kiki SPIKE 2 ZIP",
                                         gameImagePicker(native::directoryOf(state->pendingImportSource)));
            if (!file.empty()) {
                applyImportWithCard(state, true, {}, file);
                return;
            }
        }
    }
    // Release our temporary card before checking for an empty library.
    if (result) result->pendingCard.reset();
    if (result && !state->pendingImportTableDirectory.empty() &&
        samePath(fs::path(result->destination).parent_path().wstring(),
                 kiki::native::library_onboarding::tableImagesDirectory(state->pendingImportTableDirectory)) &&
        !(GetFileAttributesW(fs::path(result->destination).parent_path().c_str()) & FILE_ATTRIBUTE_REPARSE_POINT))
        removeEmptyImportScaffold(result->destination);
    if (result && result->supportUnavailable && !cancelled) return;
    kiki::native::notice::show(
        state->window,
        (error + L"\r\n\r\nThe source was not modified. Your source and destination choices were preserved. Review the error above before retrying.").c_str(),
        cancelled ? L"Installation cancelled" : L"Installation did not complete",
        MB_OK | (cancelled ? MB_ICONINFORMATION : MB_ICONERROR));
}

static bool isStoredGameZip(const std::wstring &path) {
    return _wcsicmp(fs::path(path).extension().c_str(), L".zip") == 0 &&
           native::rom_set::inspectRomSet(path, nullptr, nullptr);
}

void previewImport(AppState *state) {
    const std::wstring source = state->pendingImportSource;
    const std::wstring destination = state->pendingImportDestination;
    const std::wstring key = state->pendingImportKey;
    kiki::native::rom_set_install::Result identity;
    std::wstring error;
    const bool archive = kiki::native::rom_set_install::archiveSource(source, &identity, &error);
    if (!archive && kiki::native::rom_bundle::isPackagePath(source)) {
        bool native = false;
        if (kiki::native::rom_bundle::inspectPackage(source, nullptr, &native) && native) {
            const bool ready = !destination.empty() && GetFileAttributesW(destination.c_str()) == INVALID_FILE_ATTRIBUTES;
            kiki::native::notice::show(state->window,
                ready ? L"Kiki will verify the native game package before installing it."
                      : L"Choose a new destination that does not already exist.",
                ready ? L"Package is ready" : L"Package needs attention",
                MB_OK | (ready ? MB_ICONINFORMATION : MB_ICONWARNING));
            return;
        }
    }
    if (archive || kiki::native::rom_bundle::isPackagePath(source) ||
        isStoredGameZip(source)) {
        const auto target = fs::path(destination).parent_path() / (kiki::native::wide(identity.setName) + L".zip");
        const bool ready = archive && !destination.empty() && GetFileAttributesW(target.c_str()) == INVALID_FILE_ATTRIBUTES;
        if (archive && !ready) error = L"Choose an unused ROM set destination.\r\n\r\n" + target.wstring();
        kiki::native::notice::show(state->window, ready
                ? (L"Kiki will verify and install the ROM set at\r\n\r\n" + target.wstring()).c_str()
                : error.c_str(), ready ? L"ROM set is ready" : L"ROM set needs attention",
                MB_OK | (ready ? MB_ICONINFORMATION : MB_ICONWARNING));
        return;
    }
    const auto report = kiki::native::importplan::planRomSet(
        source, kiki::native::directoryOf(destination), key);
    const std::wstring heading = report.ready
        ? L"Kiki will identify the game and create one verified ROM set ZIP."
        : L"Correct the following issue, then retry the import.";
    std::wstring notice = heading;
    if (!report.ready && !report.issues.empty()) {
        notice += L"\r\n\r\n" +
                  kiki::native::wide(report.issues.front().message);
        if (!report.issues.front().path.empty())
            notice += L"\r\n\r\n" + report.issues.front().path;
    }
    kiki::native::notice::show(state->window, notice.c_str(),
                report.ready ? L"Import is ready" : L"Import needs attention",
                MB_OK | (report.ready ? MB_ICONINFORMATION : MB_ICONWARNING));
}

// Only offer a profile after the ZIP layout and ARM executable have passed
// inspection. Never turn a damaged set, a table or a card into a manual match.
static std::string chooseCompactProfile(AppState *state, const std::wstring &source) {
    const auto profiles = native::runtimeMachineProfiles(state->probe.path);
    std::vector<native::choice::Item> items;
    std::vector<std::string> names;
    for (const auto &profile : *profiles) {
        std::string set;
        if (profile.platform != L"spike2" ||
            !native::rom_set::setNameForGame(native::utf8(profile.gameDirectory),
                                             native::utf8(profile.gameVersion), &set)) continue;
        names.push_back(set);
        items.push_back({static_cast<int>(names.size()), profile.profileId, native::wide(set)});
    }
    if (items.empty()) {
        native::notice::show(state->window, L"No SPIKE 2 profiles are available in the selected runtime.",
                             L"ROM profile", MB_OK | MB_ICONWARNING);
        return {};
    }
    const int picked = native::choice::showFileChoices(state->window, L"ROM profile",
        L"Which game and version is this ROM based on?", fs::path(source).filename().wstring(),
        L"", items, 0, dialogTheme(state));
    return picked > 0 && static_cast<size_t>(picked) <= names.size() ? names[picked - 1] : std::string{};
}

void applyImport(AppState *state, bool skipConfirmation) {
    applyImportWithCard(state, skipConfirmation, {});
}

static void applyImportWithCard(AppState *state, bool skipConfirmation, std::shared_ptr<PendingCard> card,
                                std::wstring librarySource) {
    const std::wstring source = state->pendingImportSource;
    const std::wstring destination = state->pendingImportDestination;
    std::wstring key = state->pendingImportKey;
    kiki::native::rom_set_install::Result identity;
    native::rom_set_install::AutomaticSupport support;
    bool archive = !card && native::rom_set_install::archiveSource(source, &identity, nullptr);
    if (!archive && identity.needsProfile) {
        support.selectedSet = chooseCompactProfile(state, source);
        if (support.selectedSet.empty()) return;
        archive = native::rom_set_install::stage::identifySet(
            source, &identity, nullptr, support.selectedSet);
    }
    bool nativePackage = false;
    if (!archive && kiki::native::rom_bundle::isPackagePath(source) &&
        (!kiki::native::rom_bundle::inspectPackage(source, nullptr, &nativePackage) || !nativePackage ||
         destination.empty() || GetFileAttributesW(destination.c_str()) != INVALID_FILE_ATTRIBUTES)) {
        previewImport(state);
        return;
    }
    if (!archive && !nativePackage && !card && isStoredGameZip(source)) {
        previewImport(state);
        return;
    }
    if (archive && identity.vpmu && librarySource.empty()) {
        for (const auto &table : state->tables)
            for (const auto &root : table.extractedRomRoots)
                support.candidates.push_back(root);
    }
    bool extended = native::card::extended(identity.platform) || card != nullptr;
    if (!archive && !nativePackage && !card) {
        const auto images = kiki::native::directoryOf(destination);
        auto report = kiki::native::importplan::planRomSet(source, images, key);
        if (!report.ready) { previewImport(state); return; }
        extended = native::card::extended(report.platform) || (native::card::hasReader && report.platform.empty() && !key.empty());
    }
    if (!nativePackage && !romSetRuntimeReady(state, extended)) return;
    const std::wstring prompt = nativePackage
        ? L"Install and verify this native game package?\r\n\r\n" + source
        : identity.vpmu
        ? L"Install this VPMU SPIKE 2 ROM with separate Kiki saves?\r\n\r\n"
          L"Kiki downloads 61 MiB of system data from Stern only if needed.\r\n\r\n" + source
        : archive
        ? L"Install and verify this ROM set?\r\n\r\n" + source
        : L"Create a verified ROM set ZIP from this SD-card image?\r\n\r\n" + source +
          L"\r\n\r\nThe source stays unchanged.";
    if (!skipConfirmation &&
        kiki::native::notice::show(state->window, prompt.c_str(),
                    L"Install game files",
                    MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) return;
    // Both jobs compete for the same disk and the same status line; one
    // transfer at a time keeps the progress reports honest.
    if (kiki::native::game_download_window::sternDownloadInProgress()) {
        kiki::native::notice::show(
            state->window,
            L"Wait for the Stern download to finish, or cancel it, before installing.",
            L"Download in progress", MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (state->extractionRunning.exchange(true)) return;
    if (state->extractionWorker.joinable()) state->extractionWorker.join();
    state->extractionCancel.store(false);
    state->extractionInstallsRomSet = true;
    appendStatus(state, L"Installing and verifying the game...");
    showExtractionProgress(state, true);
    const HWND window = state->window;
    auto *cancel = &state->extractionCancel;
    state->extractionWorker = std::thread(
        [source, destination, key, archive, nativePackage, card, window, cancel, librarySource,
         vpmu = identity.vpmu, support = std::move(support)]() mutable {
            auto result = std::make_unique<ExtractionWorkResult>();
            result->destination = destination;
            const auto publishProgress = [window, cancel](
                const kiki::native::extract::Progress &progress) {
                    if (cancel->load()) return false;
                    auto *copy = new kiki::native::extract::Progress(progress);
                    if (!PostMessageW(window, kExtractionProgressMessage, 0,
                                      reinterpret_cast<LPARAM>(copy))) {
                        delete copy;
                        return false;
                    }
                    return !cancel->load();
                };
            if (nativePackage) {
                kiki::native::rom_bundle::Result packageResult;
                result->ok = kiki::native::rom_bundle::extractPackage(
                    source, destination, &packageResult, &result->error,
                    [&](const kiki::native::rom_bundle::Progress &progress) {
                        return publishProgress(
                            {progress.percent, progress.phase,
                             progress.currentFile});
                    });
            } else {
                kiki::native::rom_set_install::stage::TemporaryImage expanded;
                kiki::native::rom_set_install::Result installed;
                const auto parent = kiki::native::directoryOf(destination);
                if (vpmu) {
                    result->ok = native::rom_set_install::installPreparedSet(
                        source, parent, &installed, &result->error, publishProgress, {}, librarySource, &support);
                    result->supportUnavailable = support.unavailable;
                } else if (archive) {
                    result->ok = native::rom_set_install::installFromArchive(
                        source, parent, &installed, &result->error, publishProgress);
                } else {
                    result->ok = native::rom_set_install::installFromImage(
                        card ? card->path : source, parent, &installed, &result->error,
                        publishProgress, &expanded.path, nullptr, key);
                }
                if (result->ok) {
                    result->destination = installed.setPath;
                } else if (!archive && extractionNeedsKey(result->error)) {
                    result->pendingCard = card;
                    if (!expanded.path.empty()) {
                        result->pendingCard = std::make_shared<PendingCard>();
                        result->pendingCard->path.swap(expanded.path);
                    }
                }
            }
            // Once publication succeeds, a late Cancel cannot undo the install.
            result->cancelled = !result->ok && (cancel->load() ||
                result->error.find(L"cancel") != std::wstring::npos ||
                result->error.find(L"Cancel") != std::wstring::npos);
            if (!PostMessageW(window, kExtractionFinishedMessage, 0,
                              reinterpret_cast<LPARAM>(result.get())))
                return;
            result.release();
        });
}

}  // namespace kiki::gadget_app
