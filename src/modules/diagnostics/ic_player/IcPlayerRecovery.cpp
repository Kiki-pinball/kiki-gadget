#define NOMINMAX
#include "IcPlayerWindowDetail.h"
#include "platform/windows/dialogs/ChoiceDialog.h"
#include "platform/windows/dialogs/TextEntryDialog.h"
#include <shobjidl.h>
#include <algorithm>

namespace kiki::native::ic_player_window {
namespace {
std::wstring recoverySource(HWND owner, bool fromFile) {
    IFileOpenDialog *dialog = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) return {};
    DWORD options = 0;
    HRESULT status = dialog->GetOptions(&options);
    if (SUCCEEDED(status)) status = dialog->SetOptions(options | (fromFile ? FOS_FILEMUSTEXIST : FOS_PICKFOLDERS) | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    if (SUCCEEDED(status)) status = dialog->SetTitle(fromFile ? L"Select kiki-gadget-settings.json" : L"Select the original table, library, or Gadget data folder");
    if (SUCCEEDED(status)) status = dialog->Show(owner);
    std::wstring result;
    IShellItem *item = nullptr;
    if (SUCCEEDED(status) && SUCCEEDED(dialog->GetResult(&item))) {
        PWSTR path = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) { result = path; CoTaskMemFree(path); }
        item->Release();
    }
    dialog->Release();
    return result;
}
}

void Window::Impl::cancelRecovery() {
    if (recoveryCancel) recoveryCancel->store(true);
    recoveryWorkers.cancelAll();
    if (window) KillTimer(window, recoveryTimer);
    recoveryProgress.close(false);
    recoveryJob.reset();
}

void Window::Impl::beginRecovery() {
    if (recoveryJob) return;
    const auto theme = tool_theme::dialogForPalette(palette());
    const int action = choice::showConfirmation(window, L"Recover or import players", L"Reconnect players to their saved progress",
        L"Choose the original table or old Gadget data folder. Gadget will look for saved player identities and game progress. "
        L"Scanning is read-only and works offline. Game saves will not be moved or replaced.",
        {{1, L"Choose folder", L"Review saved players before restoring."}, {3, L"Import from settings", L"Choose players from kiki-gadget-settings.json."}},
        L"Keep the current setup.", theme);
    if (action == 3) {
        const auto file = recoverySource(window, true);
        if (file.empty()) return;
        ic::PlayerStore incoming;
        std::wstring error;
        if (!ic::recovery::readPortable(file, incoming, &error)) { setStatus(error); return; }
        while (!incoming.players().empty()) {
            ic::PlayerStore current;
            if (!current.load(path(), &error)) { setStatus(error); return; }
            std::vector<choice::Item> items;
            std::vector<bool> replacements;
            for (const auto &player : incoming.players()) {
                const auto id = ic::identityOf(player);
                const auto match = std::find_if(current.players().begin(), current.players().end(),
                    [&](const auto &row) { return !_stricmp(row.text("user_uuid").c_str(), id.uuid.c_str()); });
                const bool replace = match != current.players().end();
                replacements.push_back(replace);
                const auto detail = replace ? L"Replace profile for " + wide(ic::identityOf(*match).name)
                                            : std::wstring(L"Add new player");
                items.push_back({static_cast<int>(items.size()+1), wide(id.name), detail + L"\r\n" + wide(id.uuid)});
            }
            items.push_back({-1, L"Done", L"Leave remaining players unchanged."});
            const int pick = choice::show(window, L"Import from settings", L"Choose a player",
                L"Import one at a time. Only identical player IDs can be replaced. Saved games stay in place.",
                items, 0, theme);
            if (pick <= 0 || static_cast<size_t>(pick) > replacements.size()) return;
            const auto player = incoming.players()[pick-1];
            const bool replace = replacements[pick-1];
            if (replace && choice::showConfirmation(window, L"Import from settings", L"Replace this profile?",
                L"Use " + wide(ic::identityOf(player).name) + L" from settings for this ID, including its login code, initials, avatar and color. Gadget will back up the player file.",
                {{1, L"Replace profile", L""}}, L"", theme) != 1) continue;
            if (session && session->state().mode != advanced_session::Mode::None) {
                setStatus(L"Stop the game before importing players."); return;
            }
            std::filesystem::path backup;
            if (!ic::recovery::writersStopped(&error) ||
                !ic::recovery::importPlayer(player, replace, path(), &backup, &error)) { setStatus(error); return; }
            loadStore();
            setStatus(L"Imported " + wide(ic::identityOf(player).name) +
                (backup.empty() ? std::wstring() : L". Backup: " + backup.wstring()));
            incoming.remove(player.text("id"));
        }
        setStatus(L"All players imported.");
        return;
    }
    if (action != 1) return;
    const auto root = recoverySource(window, false);
    if (root.empty()) return;
    recoveryJob = std::make_shared<RecoveryJob>();
    const auto job = recoveryJob;
    recoveryCancel = recoveryWorkers.run([job, root](const tool_workers::CancelToken &cancel) {
        try { job->scan = ic::recovery::scan(root, *cancel); }
        catch (...) { job->scan.error = L"The folder could not be scanned. Nothing was changed."; }
        job->done.store(true);
    });
    if (!recoveryProgress.show(instance, window, L"Find saved players", palette(), [this] {
        if (recoveryCancel) recoveryCancel->store(true);
        recoveryProgress.disableCancel();
    })) { cancelRecovery(); setStatus(L"Could not open recovery progress. Nothing was changed."); return; }
    recoveryProgress.setStatus(L"Looking for saved player identities", root);
    recoveryProgress.setIndeterminate(true);
    if (!SetTimer(window, recoveryTimer, 100, nullptr)) { cancelRecovery(); setStatus(L"Could not start recovery. Please retry."); }
}

void Window::Impl::finishRecovery() {
    if (!recoveryJob || !recoveryJob->done.load()) return;
    auto result = std::move(recoveryJob->scan);
    const bool cancelled = recoveryCancel && recoveryCancel->load();
    KillTimer(window, recoveryTimer);
    recoveryJob.reset(); recoveryCancel.reset(); recoveryProgress.close(); recoveryWorkers.reap();
    if (cancelled) { setStatus(L"Recovery scan cancelled. Nothing was changed."); return; }
    const auto theme = tool_theme::dialogForPalette(palette());
    const auto message = [&](const std::wstring &title, const std::wstring &body) {
        choice::show(window, L"Recover saved players", title, body, {{1, L"Back to players", L""}}, 1, theme);
    };
    if (!result.error.empty()) { message(L"Nothing was changed", result.error); return; }
    std::wstring warning;
    for (size_t i = 0; i < std::min<size_t>(result.warnings.size(), 6); ++i) warning += L"\r\n" + result.warnings[i];
    if (result.warnings.size() > 6) warning += L"\r\nAdditional files could not be read; select a smaller folder to inspect them.";
    if (result.candidates.empty()) {
        message(L"No saved players found", L"Select the old table folder containing kiki/states, or the old KikiData folder. "
            L"Deleted saves cannot be recovered by this feature." + warning); return;
    }
    ic::PlayerStore current;
    std::wstring error;
    if (!current.load(path(), &error)) { message(L"Current player file needs attention", error); return; }
    std::vector<choice::Item> items;
    for (size_t i = 0; i < result.candidates.size(); ++i) {
        const auto &candidate = result.candidates[i];
        const auto found = std::find_if(current.players().begin(), current.players().end(), [&](const auto &player) { return player.text("user_uuid") == candidate.uuid; });
        const bool present = found != current.players().end();
        const auto name = present ? ic::identityOf(*found).name : candidate.name;
        std::wstring detail = (present ? L"Already in Gadget. " : L"Missing from Gadget. ") +
            std::to_wstring(candidate.saves.size()) + L" saved records.";
        detail += L"\r\n" + wide(candidate.uuid);
        const auto &sources = candidate.saves.empty() ? candidate.playerStores : candidate.saves;
        if (!sources.empty()) detail += L"\r\n" + sources.front().wstring();
        items.push_back({static_cast<int>(i + 1), name.empty() ? L"Unnamed saved player" : wide(name), detail});
    }
    const auto selectedItem = choice::show(window, L"Recover saved players", L"Choose the original player",
        L"Match the name, saved progress, and folder. A matching name alone does not identify a player. "
        L"If the player is already present, reconnect the moved table folder through Add game." + warning,
        items, 0, theme);
    if (selectedItem < 1 || static_cast<size_t>(selectedItem) > result.candidates.size()) return;
    const auto &candidate = result.candidates[selectedItem - 1];
    const auto found = std::find_if(current.players().begin(), current.players().end(), [&](const auto &player) { return player.text("user_uuid") == candidate.uuid; });
    const bool present = found != current.players().end();
    std::wstring name = wide(present ? ic::identityOf(*found).name : candidate.name);
    if (!present && !text_entry::show(window, L"Recover saved player", L"Name for the recovered player", name, &name, theme)) return;
    const auto picked = choice::showConfirmation(window, L"Recover saved player", present ? L"Use this existing player?" : L"Restore this player's original identity?",
        name + L"\r\n" + wide(candidate.uuid) + L"\r\n\r\nExisting players remain. This player becomes active. "
        L"Gadget backs up the current player file before saving. Game saves are unchanged. "
        L"A recovered player may receive a new local login code, while keeping the original saved identity.",
        {{1, present ? L"Set as active" : L"Restore player", L"Stop any running ROM or VPX table first."}}, L"Change nothing.", theme);
    if (picked != 1) return;
    if (session && session->state().mode != advanced_session::Mode::None) {
        message(L"Stop the current game first", L"Stop the ROM and close any VPX table, then recover the player again."); return;
    }
    std::filesystem::path backup;
    if (!ic::recovery::restore(candidate, path(), utf8(name), &backup, &error)) { message(L"Recovery could not finish", error); return; }
    loadStore();
    message(L"Player ready", L"The original identity is selected. If the game folder moved, use Add game to reconnect the existing table folder, "
        L"then select this player. Enable local Insider Connected if needed. Game saves were not changed." +
        (backup.empty() ? std::wstring() : L"\r\n\r\nPlayer-file backup: " + backup.wstring()));
    setStatus(L"Recovered player selected. Reconnect the existing game folder if needed.");
}
}  // namespace kiki::native::ic_player_window
