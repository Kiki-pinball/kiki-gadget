#include "BackglassWindowDetail.h"
#include "TopperLibrary.h"
#include "TopperSource.h"

#include <optional>

namespace kiki::native::backglass {

std::optional<TransliteOption> kikiTopperLibraryImage(const State &state) {
    auto choices = kikiTopperChoices(state.transliteFiles, state.context.gameId, false);
    if (!choices.empty()) return choices.front();
    return std::nullopt;
}

void useKikiTopper(State &state) {
    if (!state.context.kikiPromptBlocked.empty()) {
        state.setMessage(state.context.kikiPromptBlocked);
        return;
    }
    if (!state.context.offerKikiTopper) return;
    if (state.context.kikiLedTopper) {
        if (state.context.onKikiTopperActivated)
            state.context.onKikiTopperActivated();
        const std::wstring done =
            L"The Kiki topper choice is saved. Any required artwork must finish downloading before it can show. "
            L"Switch toppers any time using Manage toppers.";
        state.setMessage(done);
        if (state.context.reportStatus) state.context.reportStatus(done);
        return;
    }
    if (const auto image = kikiTopperLibraryImage(state)) {
        if (topper_media::inventory(state.context.tablePath).image.matches(
                topper_media::driveRow(image->file.id))) {
            if (state.context.onKikiTopperActivated)
                state.context.onKikiTopperActivated();
        } else {
            // Select the screen presentation only after its artwork installs.
            installTopperLibraryOption(state, *image);
        }
        return;
    }
    state.setMessage(L"The Kiki library has no topper for this game yet.");
}

bool kikiTopperActiveNow(const State &state) {
    return state.context.activeTopperKind
        ? state.context.activeTopperKind() == L"kiki" : state.context.kikiTopperActive;
}

void toggleKikiTopper(State &state) {
    if (kikiTopperActiveNow(state)) {
        if (state.context.onTopperOff) state.context.onTopperOff();
    } else {
        useKikiTopper(state);
    }
    state.refreshInstalledStatus();
    state.refreshActions();
    InvalidateRect(GetDlgItem(state.window, IdOptions), nullptr, FALSE);
}

}  // namespace kiki::native::backglass
