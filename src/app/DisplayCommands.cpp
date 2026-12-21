#include "KikiGadgetOperations.h"
#include "platform/windows/DisplayShortcutDialogs.h"

namespace kiki::gadget_app {

void rotatePlayfieldDisplay(AppState *state, HWND owner) {
    if (!state) return;
    kiki::native::display_dialog::rotatePlayfieldDisplay(dialogTheme(state), owner ? owner : state->window,
        [state](const std::wstring &message) { appendStatus(state, message); });
}

void changeDisplayScaling(AppState *state, HWND owner) {
    if (!state) return;
    kiki::native::display_dialog::changeDisplayScaling(dialogTheme(state), owner ? owner : state->window,
        [state](const std::wstring &message) { appendStatus(state, message); });
}

void runDisplayBinding(AppState *state, size_t index, HWND owner) {
    if (state && !owner) owner = state->window;
    if (!state || index < 4 || index >= state->workbench.inputBindings.size()) return;
    const auto action = state->workbench.inputBindings[index].display;
    namespace behavior = kiki::native::display_action;
    if (action.behavior == behavior::Behavior::Ask) {
        if (action.kind == behavior::Kind::Scaling) changeDisplayScaling(state, owner);
        else rotatePlayfieldDisplay(state, owner);
        return;
    }
    std::wstring error;
    if (!kiki::native::display::applyAction(action, &error)) {
        appendStatus(state, error);
        const int picked = kiki::native::choice::show(owner, L"Display shortcut",
            L"The display action could not run", error,
            {{1, L"Configure this shortcut...", L"Choose the display and behavior to save."},
             {2, L"Close", L"Leave the shortcut unchanged."}}, 2, dialogTheme(state));
        if (picked == 1) configureDisplayBinding(state, index, owner);
    } else appendStatus(state, behavior::summary(action));
}

void configureDisplayBinding(AppState *state, size_t index, HWND owner) {
    if (!state || index < 4 || index >= state->workbench.inputBindings.size()) return;
    auto action = state->workbench.inputBindings[index].display;
    if (!owner) owner = state->window;
    if (!kiki::native::display_dialog::configure(dialogTheme(state), owner, action)) return;
    const auto previous = state->workbench.inputBindings[index].display;
    state->workbench.inputBindings[index].display = action;
    std::wstring error;
    if (!kiki::native::workbench::saveSettings(state->paths, state->workbench, &error)) {
        state->workbench.inputBindings[index].display = previous;
        kiki::native::notice::show(owner, error.c_str(), L"Shortcut was not saved", MB_OK | MB_ICONERROR);
    }
}
}  // namespace kiki::gadget_app
