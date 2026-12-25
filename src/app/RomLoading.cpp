#include "KikiGadgetOperations.h"

namespace kiki::gadget_app {

void finishRomLoading(AppState *state) {
    state->openToolkitOnDisplay = false;
    state->romLoading.reset();
    state->workspaceWindows.refresh(false);
}

ULONGLONG beginRomLoading(AppState *state, const std::wstring &gameIdentity, ULONGLONG requestedAt) {
    state->romLoading.begin(requestedAt ? requestedAt : GetTickCount64());
    const auto paintedAt = requestedAt ? state->workspaceWindows.beginRomSession(requestedAt) : 0;
    if (!requestedAt) state->workspaceWindows.refresh(false);
    // The shared display banner is the loading surface on every platform.
    // Keep game identity in the log rather than opening a second progress UI.
    appendStatus(state, L"Loading " + gameIdentity + L"...");
    return paintedAt;
}

void serviceRomLoading(AppState *state) {
    if (!state->romLoading.active() || state->romStart.busy()) return;
    const auto frame = state->runtime->displaySnapshot();
    const bool hasDisplay = frame && frame->width && frame->height && !frame->bgra.empty();
    using native::rom_loading::Update;
    switch (state->romLoading.observe(state->runtime->running(), hasDisplay, GetTickCount64())) {
    case Update::DisplayAvailable:
        if (state->openToolkitOnDisplay) {
            state->openToolkitOnDisplay = false;
            state->workspaceWindows.showPalette();
        }
        appendStatus(state, L"ROM display available. The game's own boot sequence may continue.");
        break;
    case Update::Stopped:
        break; // The normal runtime lifecycle reports the exit and its state.
    case Update::Slow:
        appendStatus(state, L"The ROM has not published a display yet; still waiting.");
        break;
    case Update::None:
        break;
    }
}

} // namespace kiki::gadget_app
