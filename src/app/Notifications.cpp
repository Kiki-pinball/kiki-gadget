#include "KikiGadgetOperations.h"
#include "modules/launchpad/notes/GameNotes.h"
#include "modules/launchpad/notes/NotificationPolicy.h"

namespace kiki::gadget_app {
namespace {
namespace policy = kiki::native::notifications;

bool initializeNotifications(AppState *state) {
    if (!state->notificationsInitialized) {
        std::wstring error;
        state->notificationsInitialized = state->notifications.initialize(GetModuleHandleW(nullptr), &error);
        if (!error.empty()) appendStatus(state, error);
    }
    state->notifications.setPalette(state->workbench.launchpadPalette);
    return state->notificationsInitialized;
}

auto hideNotification(AppState *state, const std::wstring &key) {
    return [state, key]() {
        const auto previous = state->workbench.notifications;
        state->workbench.notifications.hide(key);
        std::wstring error;
        if (kiki::native::workbench::saveSettings(state->paths, state->workbench, &error)) return true;
        state->workbench.notifications = previous;
        appendStatus(state, L"Notification preference could not be saved: " + error);
        return false;
    };
}
}

void notifyGameLaunch(AppState *state, const std::wstring &profile) {
    const auto *note = applicableGameNote(state, profile);
    if (!note) return;
    const auto key = kiki::native::game_notes::notificationKey(*note);
    state->log.write(L"[game-note] " + note->title + L": " + note->text);
    if (!state->workbench.notifications.allows(policy::Category::LaunchNote, key) || !initializeNotifications(state)) return;
    state->notifications.show(key, note->title, note->text, {}, hideNotification(state, key));
}

} // namespace kiki::gadget_app
