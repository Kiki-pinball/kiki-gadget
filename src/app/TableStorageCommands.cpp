#include "KikiGadgetOperations.h"
#include "GamePreparationMutex.h"
#include "TableStorageSidecars.h"
#include "StorageFolderDialog.h"
#include "platform/windows/DataManagement.h"
#include "modules/game_import/relink/TableStorage.h"
#include "modules/updates/installation/IniFileDetail.h"

namespace kiki::gadget_app {
namespace {
namespace ini = native::maintenance::detail;
fs::path preferences(const AppState *state) {
    return fs::path(state->paths.configDirectory) / L"table-storage.ini";
}
void storageError(AppState *state, const std::wstring &message) {
    native::notice::show(state->window, message.c_str(), L"ROM and save folders", MB_OK | MB_ICONWARNING);
}
std::wstring label(const std::wstring &path) {
    return path.empty() ? L"Beside each table" : path;
}
bool chooseParent(AppState *state, const wchar_t *title, std::wstring *path) {
    const auto chosen = choosePath(state->window, true, title, folderPicker(*path));
    if (chosen.empty()) return false;
    *path = chosen;
    return true;
}
std::wstring targetFor(const fs::path &table, const wchar_t *kind, const std::wstring &parent) {
    return (fs::path(parent) / table.filename() / kind).wstring();
}

struct FolderMove {
    fs::path table;
    const wchar_t *kind;
    std::wstring target;
};
bool canMove(AppState *state) {
    if (native::data_management::vpxRunning()) {
        storageError(state, L"Close Visual Pinball before moving ROMs or saves.");
        return false;
    }
    if (libraryInventoryCanChange(state) && !state->extractionRunning && !state->storageMove.busy() &&
        !state->selectedGamePreparation.busy() && !state->updateWorkRunning)
        return true;
    storageError(state, L"Finish the current game or library operation before moving files.");
    return false;
}
void startMoves(AppState *state, std::vector<FolderMove> moves) {
    if (moves.empty() || !canMove(state)) return;
    if (!state->storageProgress.show(GetModuleHandleW(nullptr), state->window, L"Moving game files",
            state->workbench.launchpadPalette, {})) return;
    state->storageProgress.setStatus(L"Copying and verifying game files", moves.size() == 1 ?
        moves.front().target : std::to_wstring(moves.size()) + L" game folders");
    state->storageProgress.setIndeterminate(true);
    state->storageMove.request([moves = std::move(moves)](const auto &) {
        const std::lock_guard<std::mutex> lock(gamePreparationMutex());
        size_t completed = 0;
        for (const auto &move : moves) {
            std::vector<std::wstring> sidecars;
            std::wstring error;
            const auto anchor = fs::path(L"kiki") / move.kind;
            if (!storageSidecars(move.table, move.kind, &sidecars, &error) ||
                !writeStorageSidecars(sidecars, move.kind, anchor.wstring(), &error) ||
                !native::table_storage::relocate(move.table, move.kind, move.target, true, &error) ||
                !writeStorageSidecars(sidecars, move.kind, move.target, &error))
                return L"Stopped at " + move.table.wstring() + L" (" + move.kind + L").\r\n" + error +
                    (moves.size() == 1 ? L"" : L"\r\nFolders completed: " + std::to_wstring(completed));
            ++completed;
        }
        return std::wstring();
    });
}
void offerLibraryMove(AppState *state, const std::wstring &images, const std::wstring &states) {
    std::vector<FolderMove> moves;
    for (const auto &game : state->tables) {
        if (game.standaloneExtractedRoot || game.integration != TableIntegration::Kiki ||
            !native::directoryExists(game.directory)) continue;
        for (const auto kind : {L"images", L"states"}) {
            const auto &parent = std::wstring_view(kind) == L"images" ? images : states;
            const auto current = native::library_onboarding::plannedStorageDirectory(game.directory, kind, {});
            const auto target = parent.empty() ? (fs::path(game.directory) / L"kiki" / kind).wstring() :
                targetFor(game.directory, kind, parent);
            if (!samePath(current, target)) moves.push_back({game.directory, kind, target});
        }
    }
    if (moves.empty()) { appendStatus(state, L"The installed table folders already use these locations."); return; }
    const auto summary = L"Apply the saved locations to " + std::to_wstring(moves.size()) +
        L" ROM or save folders?\r\n\r\nROMs: " + label(images) + L"\r\nSaves: " + label(states) +
        L"\r\n\r\nClose VPX first. Each folder is copied and verified before the original is removed.";
    if (native::notice::show(state->window, summary.c_str(), L"Move installed game files?",
            MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES) startMoves(state, std::move(moves));
}
}
std::wstring storageParent(const AppState *state, const wchar_t *kind) {
    std::string bytes;
    if (!ini::readSmallFile(preferences(state).wstring(), &bytes, nullptr)) return {};
    return native::wide(ini::locate(bytes, "storage", native::utf8(kind)).rawValue);
}

bool chooseStorageDefaults(AppState *state, bool firstSetup) {
    const auto file = preferences(state).wstring();
    if (firstSetup && native::regularFile(file)) return true;
    storage_dialog::Locations locations{storageParent(state, L"images"), storageParent(state, L"states")};
    if (!storage_dialog::show(state->window, state->workbench.launchpadPalette, firstSetup, locations,
            [](HWND owner, const wchar_t *title, const std::wstring &current) {
                return choosePath(owner, true, title, folderPicker(current));
            })) return false;
    std::wstring error;
    if (!ini::writeReplacement(file, "[storage]\r\nimages=" + native::utf8(locations.roms) +
            "\r\nstates=" + native::utf8(locations.saves) + "\r\n", &error)) {
        storageError(state, error);
        return false;
    }
    if (locations.moveExisting) offerLibraryMove(state, locations.roms, locations.saves);
    return true;
}

bool prepareTableStorage(AppState *state, const std::wstring &table, bool newWorkspace) {
    for (const auto kind : {L"images", L"states"}) {
        const auto parent = storageParent(state, kind);
        if (parent.empty()) continue;
        std::wstring error;
        const auto planned = newWorkspace ? targetFor(table, kind, parent) :
            native::library_onboarding::plannedStorageDirectory(table, kind, parent);
        const auto local = (fs::path(table) / L"kiki" / kind).wstring();
        if (samePath(planned, local)) continue;
        std::vector<std::wstring> sidecars;
        bool unsupported = false;
        if (!storageSidecars(table, kind, &sidecars, &error) ||
            !native::table_storage::relocate(table, kind, planned, newWorkspace, &error, &unsupported)) {
            if (!unsupported) {
                storageError(state, error);
                return false;
            }
            const auto prompt = error + L"\r\n\r\nUse this folder for this table instead?\r\n" + local;
            if (native::notice::show(state->window, prompt.c_str(), L"ROM and save folders",
                    MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) return false;
        }
        if (!writeStorageSidecars(sidecars, kind, unsupported ? local : planned, &error)) {
            storageError(state, error);
            return false;
        }
    }
    return true;
}

void moveSelectedTableStorage(AppState *state) {
    const auto *selected = selectedSimpleTable(state);
    if (!selected || selected->standaloneExtractedRoot || selected->integration != TableIntegration::Kiki) return;
    if (!canMove(state)) return;
    const fs::path table(selected->directory);
    const int choice = native::choice::show(state->window, L"Move game files",
        L"Which folder should Gadget move?", table.wstring(),
        {{1, L"ROM images", L"Move all installed ROM versions for this table"},
         {2, L"Game saves", L"Move this table's writable game states"}}, 1, dialogTheme(state));
    if (choice != 1 && choice != 2) return;
    const wchar_t *kind = choice == 1 ? L"images" : L"states";
    auto parent = storageParent(state, kind);
    if (!chooseParent(state, choice == 1 ? L"Choose the new parent folder for this table's ROMs"
                                        : L"Choose the new parent folder for this table's saves", &parent)) return;
    auto target = targetFor(table, kind, parent);
    native::text_entry::Options options;
    options.acceptLabel = L"Review move";
    options.detail = L"Use the suggested layout or enter the full path of a new folder.";
    options.textLimit = 2048;
    options.problemWith = [](const std::wstring &value) -> std::wstring {
        if (!fs::path(value).is_absolute() || fs::path(value).relative_path().empty())
            return L"Enter a full path to a new folder.";
        return {};
    };
    if (!native::text_entry::show(state->window, L"Game storage", L"Destination folder",
            target, &target, dialogTheme(state), options)) return;
    const auto source = native::library_onboarding::plannedStorageDirectory(table.wstring(), kind, {});
    if (native::notice::show(state->window,
        (L"From:\r\n" + source + L"\r\n\r\nTo:\r\n" + target +
         L"\r\n\r\nClose any VPX game using this table. Gadget will verify the copy before removing the original.").c_str(),
        L"Move this folder?", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) return;
    startMoves(state, {{table, kind, target}});
}
void finishStorageMove(AppState *state) {
    std::unique_ptr<std::wstring> result;
    try { result = state->storageMove.take(); }
    catch (const std::exception &error) { result = std::make_unique<std::wstring>(native::wide(error.what())); }
    if (!result) return;
    state->storageProgress.close();
    if (!result->empty()) storageError(state, *result);
    else appendStatus(state, L"Game storage is connected at the selected location.");
    forgetInspectedRoots(state);
    refreshSimpleTables(state);
}
}
