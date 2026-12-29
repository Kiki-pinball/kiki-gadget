#include "KikiGadgetOperations.h"

namespace kiki::gadget_app {

void handleBindingInput(AppState *state, kiki::native::bindings::Input input) {
    namespace bindings = kiki::native::bindings;
    if (bindings::capturing()) {
        const auto consume = bindings::captureConsumer;
        consume(input);
        return;
    }
    if (!state || !state->setupReady() || state->startupLoading || !IsWindowEnabled(state->window)) return;
    if (input.kind==L'K' && state->achievements.editingText()) return;
    const auto &assignments = state->workbench.inputBindings;
    for (size_t index = 0; index < assignments.size(); ++index) {
        const auto &assignment = assignments[index];
        const auto &keyboard = index == 0 ? state->workbench.loginHotkey : assignment.keyboard;
        if (bindings::decode(keyboard) == input || bindings::decode(assignment.gamepad) == input)
            PostMessageW(state->window, kLoginKeyMessage, index, 0);
    }
    if (input.kind == L'K') state->workspaceWindows.handleSwitchBinding(bindings::encode(input));
}

void runBindingAction(AppState *state, size_t action) {
    if (!state || !state->setupReady() || state->startupLoading || kiki::native::bindings::capturing()) return;
    if (action < 4) {
        if (state->runtime->running() || state->remoteSession.snapshot().connected)
            logInPlayerSlot(state, action);
    } else if (action == kiki::native::bindings::kInvitePlayers) {
        if (state->remoteSession.snapshot().connected) state->achievements.invitePlayers();
    } else runDisplayBinding(state, action);
}

} // namespace kiki::gadget_app
