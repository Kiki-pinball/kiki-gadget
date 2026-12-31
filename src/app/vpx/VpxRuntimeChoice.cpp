#include "../KikiGadgetOperations.h"
#include "platform/windows/PopupMenu.h"
#include "VpxRuntimeChoice.h"
#include "../TableIntegration.h"
#include "../UiStrings.h"
#include "../../modules/vpx/saves/SaveSnapshots.h"
#include "../../modules/runtime/loading/MachineLibraryNames.h"
#include "../../modules/game_import/archive/rom_set/RomSet.h"


#include <algorithm>
#include <cwchar>
#include <filesystem>

namespace kiki::gadget_app {
namespace {
constexpr UINT kMenuRestore = 3;
constexpr UINT kMenuRestorePlayer = 4;
constexpr UINT kMenuBackup = 5;

std::wstring kikiPluginDirectory(AppState *state) {
    const std::wstring vpx = findVpxExecutable(state);
    if (vpx.empty()) return {};
    return (std::filesystem::path(vpx).parent_path() / L"plugins" / L"kiki").wstring();
}
}  // namespace

namespace {
kiki::native::save_snapshots::Identity saveIdentity(AppState* state, const kiki::native::TableEntry& table) {
    const auto root = inspectRootForListing(state, selectedRomRoot(state, table));
    const auto profile = selectedTableProfileId(state, table);
    native::save_snapshots::Identity identity{profile, std::filesystem::path(root.path) / std::filesystem::u8path(root.runtime.gameBinary),
        kiki::native::machine_libraries::engineInDirectory(kikiPluginDirectory(state)),
        L"Kiki"};
    if (root.kind == "rom_set") {
        native::rom_set::SetInspection set;
        if (native::rom_set::inspectRomSet(root.path, &set, nullptr)) {
            identity.game = root.path;
            identity.gameOffset = set.gameOffset;
            identity.gameBytes = set.gameBytes;
        }
    }
    return identity;
}
void restoreSelectedSave(AppState* state, const kiki::native::TableEntry& table) {
    namespace snapshots = kiki::native::save_snapshots;
    if (state->runtime->running() || state->managedVpxProcess || state->vpxLoading) {
        appendStatus(state, L"Close the game before restoring a save snapshot."); return;
    }
    const auto path = selectedVpxLaunchPaths(state, table).statePath;
    std::wstring error;
    if (!snapshots::recover(path, &error)) { appendStatus(state,error); return; }
    const auto available = snapshots::list(path, &error);
    if (available.empty()) { appendStatus(state, error.empty()?L"No save snapshots are available.":error); return; }
    std::vector<kiki::native::choice::Item> items;
    for (size_t i=0; i<available.size(); ++i) items.push_back({static_cast<int>(i+1), available[i].description,
        std::to_wstring(available[i].bytes/1024)+L" KiB; captured before launch (UTC)"});
    const int selected=kiki::native::choice::show(state->window,L"Restore game save",L"Choose a recovery point",
        L"Restores this table's saved progress and adjustments. All local and shared IC player progress stays unchanged. A recovery copy of the current save is retained.",
        items,1,dialogTheme(state));
    if(selected<=0 || static_cast<size_t>(selected)>available.size())return;
    const auto id=available[selected-1].id;
    if(kiki::native::choice::showConfirmation(state->window,L"Restore game save",L"Replace this table's current progress?",
        L"Progress made after the selected snapshot will be replaced. The game must remain closed.",
        {{1,L"Restore selected snapshot",id}},L"Keep current progress",dialogTheme(state))!=1)return;
    const bool ok=snapshots::restore(path,saveIdentity(state,table),id,&error);
    appendStatus(state,ok?L"Save restored. Launch either supported engine when ready.":error);
    if(!ok)kiki::native::notice::show(state->window,error.c_str(),L"Save recovery needs attention",MB_OK|MB_ICONERROR);
}
void restoreSelectedPlayer(AppState* state, const kiki::native::TableEntry& table) {
    namespace snapshots=kiki::native::save_snapshots;
    if(state->runtime->running() || state->managedVpxProcess || state->vpxLoading) {
        appendStatus(state,L"Close games using this player before restoring player progress."); return;
    }
    const auto path=selectedVpxLaunchPaths(state,table).statePath;
    const auto identity=saveIdentity(state,table);
    std::wstring error;
    if(!snapshots::recover(path,&error)) { appendStatus(state,error); return; }
    const auto available=snapshots::list(path,&error);
    if(available.empty()) { appendStatus(state,error.empty()?L"No save snapshots are available.":error); return; }
    std::vector<kiki::native::choice::Item> items;
    for(size_t i=0;i<available.size();++i) items.push_back({static_cast<int>(i+1),available[i].description,L"Player backup captured with the table snapshot (UTC)"});
    const int selected=kiki::native::choice::show(state->window,L"Restore player progress",L"Choose a recovery point",
        L"This separate operation restores one player's progress for this game. It does not restore table adjustments or other players.",items,1,dialogTheme(state));
    if(selected<=0 || static_cast<size_t>(selected)>available.size()) return;
    const auto id=available[selected-1].id;
    const auto players=snapshots::players(path,identity,id,&error);
    if(players.empty()) { appendStatus(state,error.empty()?L"This snapshot has no scoped player records.":error); return; }
    items.clear();
    for(size_t i=0;i<players.size();++i) items.push_back({static_cast<int>(i+1),players[i].description,
        L"This installation's player data; game-family achievements; this model's personal best"});
    const int player=kiki::native::choice::show(state->window,L"Restore player progress",L"Choose the affected player",
        L"Other players, other games, shared identities, and score-event history remain unchanged. This game's achievements are shared across editions and versions.",
        items,0,dialogTheme(state));
    if(player<=0 || static_cast<size_t>(player)>players.size()) return;
    const auto& scope=players[player-1];
    if(kiki::native::choice::showConfirmation(state->window,L"Restore player progress",L"Replace this player's progress for this game?",
        scope.description+L"\n\nRestores this installation's player data and any backed-up game-family achievements and this model's personal best, including clearing records absent then. Other progress and identities are preserved. Shared achievements receive a new rollback generation; older IC services will refuse that history until updated. All games using this player must remain closed. Recovery copies are retained.",
        {{1,L"Restore this player's progress for this game",id}},L"Keep current progress",dialogTheme(state))!=1) return;
    const bool ok=snapshots::restorePlayer(path,identity,id,scope.uuid,&error);
    appendStatus(state,ok?L"Selected player's progress for this game restored. Table saves and other players were preserved.":error);
    if(!ok) kiki::native::notice::show(state->window,error.c_str(),L"Player recovery needs attention",MB_OK|MB_ICONERROR);
}
}

bool prepareVpxSaveSnapshot(AppState* state, const kiki::native::TableEntry& table,
                            std::function<void()>) {
    const auto profile = selectedTableProfileId(state, table);
    if (!native::save_snapshots::supported(profile)) return true;
    std::wstring error;
    if (native::save_snapshots::directLaunchAllowed(selectedVpxLaunchPaths(state, table).statePath, &error)) return true;
    explainTableRetry(state, error);
    return false;
}

bool captureVpxSaveSnapshot(AppState* state, const kiki::native::TableEntry& table,
                            std::function<void()> afterVerified) {
    namespace snapshots = kiki::native::save_snapshots;
    const auto profile = selectedTableProfileId(state, table);
    if (!snapshots::supported(profile)) return true;
    const auto path = selectedVpxLaunchPaths(state, table).statePath;
    const auto identity = saveIdentity(state, table);
    state->afterVpxSaveSnapshot = std::move(afterVerified);
    state->vpxLoadingProgress.setStatus(L"Preparing game saves...",
        L"Verifying a recovery point before opening Visual Pinball.");
    state->vpxSaveSnapshot.request([path, identity](const auto &) {
        AppState::VpxSaveSnapshotResult result;
        snapshots::Snapshot snapshot;
        std::wstring error;
        result.verified = snapshots::capture(path, identity, &snapshot, &error);
        if (result.verified) result.id = snapshot.id;
        else result.error = L"The game was not started because its save snapshot could not be verified: " + error;
        return result;
    });
    refreshRunInVpxAction(state);
    refreshRomAction(state);
    usePollTimerInterval(state, 50);
    return false;
}

void finishVpxSaveSnapshot(AppState *state) {
    std::unique_ptr<AppState::VpxSaveSnapshotResult> result;
    try { result = state->vpxSaveSnapshot.take(); }
    catch (...) {
        result = std::make_unique<AppState::VpxSaveSnapshotResult>();
        result->error = L"The game was not started because save preparation failed unexpectedly.";
    }
    if (!result) return;
    auto afterVerified = std::move(state->afterVpxSaveSnapshot);
    state->afterVpxSaveSnapshot = {};
    if (state->closeAfterVpxSaveSnapshot) {
        state->vpxLoading = false;
        state->vpxLoadingProgress.close(false);
        PostMessageW(state->window, WM_CLOSE, 0, 0);
        return;
    }
    refreshRunInVpxAction(state);
    refreshRomAction(state);
    if (!result->verified) {
        explainTableRetry(state, result->error);
        return;
    }
    appendStatus(state, L"Save snapshot verified: " + result->id);
    if (afterVerified) afterVerified();
}

int vpxSplitArrowWidth(UINT dpi) { return dpiPixels(dpi, 30); }

bool vpxSplitArrowHit(HWND button, POINT screen) {
    RECT bounds{};
    if (!GetWindowRect(button, &bounds)) return false;
    const int arrow = vpxSplitArrowWidth(GetDpiForWindow(button));
    return screen.x >= bounds.right - arrow && screen.x < bounds.right &&
           screen.y >= bounds.top && screen.y < bounds.bottom;
}

void paintVpxSplit(const DRAWITEMSTRUCT *item, COLORREF ink, RECT *label) {
    const UINT dpi = GetDpiForWindow(item->hwndItem);
    const int arrow = vpxSplitArrowWidth(dpi);
    const int divider = item->rcItem.right - arrow;
    const int inset = dpiPixels(dpi, 8);
    HPEN pen = CreatePen(PS_SOLID, std::max(1, dpiPixels(dpi, 1)), ink);
    HGDIOBJ previousPen = SelectObject(item->hDC, pen);
    MoveToEx(item->hDC, divider, item->rcItem.top + inset, nullptr);
    LineTo(item->hDC, divider, item->rcItem.bottom - inset);
    SelectObject(item->hDC, previousPen);
    DeleteObject(pen);
    // A filled chevron pointing down, centred in the arrow part.
    const int cx = divider + arrow / 2;
    const int cy = (item->rcItem.top + item->rcItem.bottom) / 2;
    const int half = dpiPixels(dpi, 5), rise = dpiPixels(dpi, 3);
    const POINT chevron[] = {{cx - half, cy - rise}, {cx + half, cy - rise}, {cx, cy + rise}};
    HBRUSH brush = CreateSolidBrush(ink);
    HPEN outline = CreatePen(PS_SOLID, 1, ink);
    HGDIOBJ previousBrush = SelectObject(item->hDC, brush);
    previousPen = SelectObject(item->hDC, outline);
    Polygon(item->hDC, chevron, 3);
    SelectObject(item->hDC, previousBrush);
    SelectObject(item->hDC, previousPen);
    DeleteObject(outline);
    DeleteObject(brush);
    label->right = divider;
}

void showVpxRuntimeMenu(AppState *state, HWND button) {
    const auto *table = selectedSimpleTable(state);
    if (!table) return;
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    if(kiki::native::save_snapshots::supported(selectedTableProfileId(state,*table))) {
        AppendMenuW(menu,MF_STRING,kMenuBackup,L"Back up saved progress now...");
        AppendMenuW(menu,MF_STRING,kMenuRestore,L"Emergency save rollback...");
        AppendMenuW(menu,MF_STRING,kMenuRestorePlayer,L"Restore player progress...");
    }
    RECT bounds{};
    GetWindowRect(button, &bounds);
    const UINT picked = kiki::native::PopupMenu(
        state->window, menu, state->workbench.launchpadPalette).choose({bounds.right, bounds.bottom}, TPM_RIGHTALIGN | TPM_TOPALIGN | TPM_NONOTIFY);
    if(picked==kMenuBackup) {
        if (state->runtime->running() || state->managedVpxProcess || state->vpxLoading) {
            appendStatus(state, L"Close the game before backing up saved progress."); return;
        }
        captureVpxSaveSnapshot(state,*table,{}); return;
    }
    if(picked==kMenuRestore) { restoreSelectedSave(state,*table); return; }
    if(picked==kMenuRestorePlayer) { restoreSelectedPlayer(state,*table); return; }
}

}  // namespace kiki::gadget_app
