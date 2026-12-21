#include "../KikiGadgetOperations.h"
#include "VpsFeedbackDialog.h"
#include "VpsPlays.h"
#include <algorithm>

namespace kiki::gadget_app::vps_ui {

void completePlay(AppState &state) {
    DWORD code = 0;
    const bool clean = GetExitCodeProcess(state.managedVpxProcess, &code) && code == 0;
    auto &plays = state.vpsPlays;
    const auto table = plays.session.finish(clean, GetTickCount64());
    if (table.empty()) return;
    std::vector<Release> due;
    if (!feedback::change(state.paths.configDirectory, [&](auto &library) {
            return library.play(table, due);
        })) {
        state.log.write(L"[vps] Could not update feedback reminders. Previous records were preserved.");
        return;
    }
    for (auto &r : due)
        if (std::none_of(plays.pending.begin(), plays.pending.end(), [&](const auto &p) { return p.same(r); }))
            plays.pending.push_back(std::move(r));
}

void offerReminders(AppState &state) {
    auto &pending = state.vpsPlays.pending;
    // The main timer also runs inside modal loops. Do not interrupt another
    // program, an open dialog, or a player starting another game.
    if (pending.empty() || state.managedVpxProcess || state.vpxLoading ||
        !IsWindowEnabled(state.window) || IsIconic(state.window) || GetForegroundWindow() != state.window)
        return;
    feedback::Library library;
    if (!feedback::read(state.paths.configDirectory, library)) { pending.clear(); return; }
    std::vector<Release> due;
    for (const auto &release : pending) {
        const auto *entry = library.find(release);
        if (entry && entry->due()) due.push_back(entry->release);
    }
    pending.clear();
    if (due.empty()) return;
    FeedbackDialog dialog(state.paths.configDirectory, state.workbench.launchpadPalette,
                          due.size() == 1 ? &due.front() : nullptr);
    dialog.group = std::move(due);
    dialog.open(state.window);
}
} // namespace kiki::gadget_app::vps_ui
