#include "KikiGadgetOperations.h"
#include "VpmuCommands.h"
#include "GameUpdates.h"
#include "TableIntegration.h"
#include "modules/game_import/vps/TablePackage.h"
#include "modules/vpx/setup/VpmuInstall.h"
#include "modules/diagnostics/logs/LogLocations.h"
#include "platform/windows/dialogs/ChoiceDialog.h"

namespace kiki::gadget_app {
namespace {
namespace packages = native::table_package;
namespace vpmu = native::vpmu_setup;

void inform(AppState *state, const std::wstring &message, const wchar_t *title = L"VPMU setup") {
    native::notice::show(state->window, message.c_str(), title, MB_OK | MB_ICONINFORMATION);
}

void prepareFiles(AppState *state, const wchar_t *title, const std::wstring &item,
                  std::function<std::wstring(const std::atomic<bool> &)> task,
                  std::function<void()> done) {
    if (!libraryInventoryCanChange(state) || state->closeDeadline ||
        !state->vpxLaunchPreparation.start([task = std::move(task)](const auto &cancel) {
            native::table_launch::Result result;
            const auto start = GetTickCount64();
            try { result.error = task(cancel); }
            catch (const std::exception &e) { result.error = native::wide(e.what()); }
            result.elapsedMs = GetTickCount64() - start;
            return result;
        })) return inform(state, L"Finish the current game or file operation first.", title);
    state->afterVpxLaunchPreparation = [state, title, done = std::move(done)](const auto &result) {
        state->vpxLoadingProgress.close(false);
        if (result.error == L"Cancelled") return;
        if (!result.error.empty()) return inform(state, result.error, title);
        done();
    };
    auto &popup = state->vpxLoadingProgress;
    popup.show(GetModuleHandleW(nullptr), state->window, title, state->workbench.launchpadPalette,
        [state] {
            state->vpxLaunchPreparation.requestCancel();
            state->vpxLoadingProgress.disableCancel();
            state->vpxLoadingProgress.setStatus(L"Cancelling...", L"Waiting for file operations to finish.");
        }, native::progress_popup::OwnerMode::KeepInteractive);
    popup.setStatus(title, item);
    popup.setIndeterminate(true);
    refreshRunInVpxAction(state);
    refreshRomAction(state);
    usePollTimerInterval(state, 50);
}

void addInstalledTable(AppState *state, const fs::path &path) {
    const auto directory = path.parent_path().wstring();
    auto next = state->workbench;
    std::wstring error;
    if (native::workbench::addTableDirectory(&next, directory) &&
        !native::workbench::saveSettings(state->paths, next, &error))
        return inform(state, L"Table installed. Add this folder to the library:\r\n" + directory + L"\r\n" + error,
                      L"Could not save library");
    state->workbench = std::move(next);
    refreshSimpleTables(state, [state, directory, path] {
        if (!selectTableDirectory(state, directory)) return;
        const auto *game = selectedSimpleTable(state);
        if (!game || !selectGameTableFile(state, *game, path.wstring(), true, false, false)) return;
        refreshSimpleSelection(state);
        appendStatus(state, L"Installed " + path.filename().wstring() + L". Check the table type and select Run in VPX.");
        highlightVpxNextStep(state);
    });
}

void choosePackage(AppState *state, const std::wstring &source, const packages::Members &members) {
    std::vector<native::choice::Item> tables;
    for (const auto &entry : members) {
        if (packages::tableEntry(entry))
            tables.push_back({static_cast<int>(tables.size()+1), native::wide(entry.name), L"VPX table"});
    }
    if (tables.empty()) return importGameVersion(state, source, {}, {});
    const int pick = tables.size() == 1 ? 1 : native::choice::show(state->window, L"Table ZIP",
        L"Choose a table", L"Each version installs in its own folder.", tables, 1, dialogTheme(state));
    if (pick < 1 || static_cast<size_t>(pick) > tables.size()) return;
    const auto files = packages::plan(members, native::utf8(tables[pick-1].title));
    if (files.empty()) return inform(state, L"Check the table and companion names, file sizes and duplicate entries.",
                                     L"Cannot install table ZIP");
    auto parent = state->setupSelections.selectedTablesDirectory;
    if (parent.empty()) parent = state->workbench.tablesRoot;
    if (!native::directoryExists(parent))
        parent = choosePath(state->window, true, L"Choose the Tables directory", folderPicker(parent));
    if (parent.empty()) return;
    auto name = files.front().name.stem().wstring();
    native::text_entry::Options options;
    options.acceptLabel = L"Install table";
    options.detail = L"Use a trusted ZIP. Keep existing versions by installing in a new folder under\r\n" + parent + L"\r\n";
    for (const auto &file : files) options.detail += L"\r\n" + file.name.wstring();
    options.problemWith = [parent](const std::wstring &value) -> std::wstring {
        auto problem = native::vps_import::folderProblem(value);
        if (!problem.empty()) return problem;
        std::error_code ec;
        if (fs::exists(fs::path(parent) / value, ec) || ec) return L"Choose a new folder name to keep both versions.";
        return {};
    };
    if (!native::text_entry::show(state->window, L"Install table ZIP", L"Name the new game folder",
                                  name, &name, dialogTheme(state), options)) return;
    const auto destination = fs::path(parent) / name;
    prepareFiles(state, L"Installing table", files.front().name.wstring(),
        [source, files, destination](const auto &cancel) { return packages::install(source, files, destination, cancel); },
        [state, path = destination / files.front().name] { addInstalledTable(state, path); });
}

void chooseRom(AppState *state, fs::path folder, const std::string &set, bool build) {
    if (!native::table_script::validRomName(set))
        return inform(state, L"The script does not identify a single set. Check the table's game name in VPMU.");
    const auto name = native::wide(set) + L".zip";
    if (folder.empty()) {
        folder = choosePath(state->window, true, L"Choose the ROM folder used by VPMU", folderPicker({}));
        if (folder.empty()) return;
    }
    const auto target = folder / name;
    if (native::regularFile(target.wstring())) return inform(state, L"Already installed:\r\n" + target.wstring());
    const auto source = choosePath(state->window, false,
        build ? L"Choose your machine's software" : (L"Choose " + name).c_str(),
        {importDownloadsFolder(state), build ? L"Game software" : L"VPMU ROM ZIP",
         build ? L"*.img;*.raw;*.iso;*.zip;*.7z;*.spk;*.code" : L"*.zip"});
    if (source.empty()) return;
    std::wstring builder;
    if (build) {
        builder = choosePath(state->window, false, L"Select your installed VPMU application",
                             {{}, L"VPMU ROM builder", L"VPMU.exe"});
        if (builder.empty()) return;
    }
    auto prompt = L"Install " + name + L" here?\r\n\r\n" + target.wstring();
    if (build) prompt += L"\r\n\r\nRun the selected VPMU builder:\r\n" + builder;
    if (native::notice::show(state->window, prompt.c_str(), L"VPMU ROM set",
                             MB_OKCANCEL | MB_ICONQUESTION | MB_DEFBUTTON2) != IDOK) return;
    prepareFiles(state, build ? L"Building VPMU set" : L"Installing VPMU set", name,
        [folder, set, source, builder](const auto &cancel) { return vpmu::installSet(folder, set, source, builder, cancel); },
        [state, target] {
            refreshSimpleSelection(state);
            inform(state, L"Installed " + target.wstring() + L"\r\nSelect Run in VPX to play.");
        });
}
} // namespace

void importTableOrGame(AppState *state, const std::wstring &source) {
    auto members = std::make_shared<packages::Members>();
    prepareFiles(state, L"Checking ZIP", fs::path(source).filename().wstring(),
        [source, members](const auto &cancel) -> std::wstring {
            std::wstring error;
            // Preserve the existing importer's own handling of non-table archives.
            if (!native::zip::inspectArchive(source, members.get(), &error)) members->clear();
            return cancel.load() ? L"Cancelled" : L"";
        }, [state, source, members] { choosePackage(state, source, *members); });
}

std::wstring vpmuPlayer(AppState *state) {
    const auto &player = state->workbench.vpmuExecutable;
    return player.empty() ? findVpxExecutable(state) : player;
}

std::wstring vpmuSettings(const std::wstring &player) {
    if (player.empty()) return {};
    const auto portable = vpmu::portableIni(player);
    if (!portable.empty()) return portable;
    wchar_t appData[32768]{};
    GetEnvironmentVariableW(L"APPDATA", appData, static_cast<DWORD>(std::size(appData)));
    const auto dir = native::log_locations::vpxPreferencesDirectory(native::directoryOf(player), appData,
        [](const auto &path) { return native::regularFile(path); });
    return dir.empty() ? std::wstring() : native::joinPath(dir, L"VPinballX.ini");
}

void showVpmuSetup(AppState *state) {
    if (!libraryInventoryCanChange(state)) return;
    identifyTableForLaunch(state);
    const auto *table = selectedSimpleTable(state);
    if (!table || table->integration != TableIntegration::Vpmu) return;
    const auto file = selectedTableFile(state, *table);
    if (file.empty()) return;
    const auto set = table->pinMameRom.name;
    for (;;) {
        const auto sidecar = native::managed_vpx::existingTableSidecar(file);
        const auto player = vpmuPlayer(state);
        const auto global = vpmuSettings(player);
        bool disabled = false;
        const auto advice = vpmu::pluginAdvice(player, global, sidecar, &disabled);
        const auto folder = vpmu::romFolder(file, player, set, global, sidecar);
        const auto rom = vpmu::romAdvice(folder, set);
        std::vector<native::choice::Item> actions{
            {1, L"Choose VPX for VPMU", L"Use a dedicated player for VPMU tables only."},
            {2, L"Install a ROM ZIP", L"Copy the matching set into VPMU's ROM folder."},
            {3, L"Build from game software", L"Use your installed VPMU app with your game image or package."}};
        if (!state->workbench.vpmuExecutable.empty())
            actions.push_back({4, L"Use the default VPX player", L"Remove the separate VPMU player choice."});
        if (disabled)
            actions.push_back({6, L"Enable VPMU for this table", L"Save the setting in the table's INI. Global VPX settings stay unchanged."});
        actions.push_back({5, L"VPMU setup guide", L"Open the VPMU project's instructions."});
        const auto choice = native::choice::show(state->window, L"VPMU setup",
            advice.empty() ? L"VPMU plugin found and enabled" : L"Check VPMU in Visual Pinball",
            player + L"\r\n" + advice + L"\r\n" + rom, actions, 1, dialogTheme(state));
        if (!choice) return;
        if (choice == 2 || choice == 3) return chooseRom(state, folder, set, choice == 3);
        if (choice == 6) {
            std::wstring error;
            if (!vpmu::enableForTable(file, sidecar, &error)) inform(state, error);
            continue;
        }
        if (choice == 5) {
            if (reinterpret_cast<INT_PTR>(ShellExecuteW(state->window, L"open",
                    L"https://github.com/VPMUnleashed/vpmu#readme", nullptr, nullptr, SW_SHOWNORMAL)) <= 32)
                inform(state, L"Could not open the VPMU guide.");
            return;
        }
        std::wstring selected;
        if (choice == 1) {
            selected = choosePath(state->window, false, L"Choose VPX for VPMU tables",
                                  vpxExecutablePicker(native::directoryOf(player)));
            if (selected.empty() || !confirmVpxExecutableUsable(state, selected)) continue;
        }
        auto next = state->workbench;
        next.vpmuExecutable = selected;
        std::wstring error;
        if (!native::workbench::saveSettings(state->paths, next, &error)) return inform(state, error);
        state->workbench.vpmuExecutable = selected;
    }
}
} // namespace kiki::gadget_app
