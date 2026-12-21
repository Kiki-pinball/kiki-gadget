#include "KikiGadgetOperations.h"

#include "modules/diagnostics/ic_player/PlayerScan.h"
#include "modules/runtime/sessions/advanced/AdvancedSession.h"

#include <cwctype>
#include <string>
#include <vector>

namespace kiki::gadget_app {
namespace {

/* The one place a login is queued, shared by the hotkey and the scanner. */
void queueLogin(AppState *state, const kiki::native::ic::Identity &player) {
    kiki::native::advanced_session::Session session(
        state->runtime.get(), &state->remoteSession);
    std::wstring error;
    if (!session.logInPlayer(player.uuid, player.name, player.loginCode,
                             &error, player.avatar, player.color)) {
        appendStatus(state, L"Log in failed: " +
                                (error.empty() ? L"the login was rejected."
                                               : error));
        return;
    }
    const std::wstring name = kiki::native::wide(player.name);
    appendStatus(state, L"Scan request for " + name +
                        L" sent to the running game. Check the player shown in the game.");
}

/* Logs in the player a scan names, and makes them the active player: a scan
 * is the machine being told who is standing at it. The scanned text is
 * private host input and is never echoed into the status line. */
void logInScannedPlayer(AppState *state, const std::string &scan) {
    const fs::path storePath = fs::path(state->paths.configDirectory) /
        L"insider-connected-players.json";
    kiki::native::ic::PlayerStore store;
    std::wstring error;
    if (!store.load(storePath.wstring(), &error)) {
        appendStatus(state, L"A scan could not be matched because the player "
                            L"list could not be read: " + error);
        return;
    }
    const kiki::native::ic::Player *player =
        kiki::native::ic::findPlayerForScan(store, scan);
    if (!player) {
        appendStatus(state,
                     L"Scanned a code that matches no Gadget player. Add that "
                     L"player, or record the code as their scan_code.");
        return;
    }
    const std::string id = player->text("id");
    const kiki::native::ic::Identity identity =
        kiki::native::ic::identityOf(*player);
    if (identity.uuid.empty() || identity.loginCode.empty()) {
        appendStatus(state,
                     L"The scanned player has no identity yet. Open Toolkit > Insider Connected > Players and choose Regenerate identity.");
        return;
    }
    if (!store.setActivePlayer(id) ||
        !store.save(storePath.wstring(), &error)) {
        appendStatus(state, error.empty()
                                ? L"Could not select the scanned player."
                                : error);
        return;
    }
    queueLogin(state, identity);
}

}  // namespace

void stopInputMonitoring(AppState *state) {
    if (state) state->inputMonitor.stop();
}

// One raw keyboard owner observes bindings while a table has focus.
void startInputMonitoring(AppState *state) {
    if (!state || !state->window) return;
    if (!state->inputMonitor.start(state->window))
        appendStatus(state, L"Keyboard input could not be enabled.");
}

void logInPlayerSlot(AppState *state, size_t slot) {
    if (!state || slot >= 4) return;
    const auto &id = state->workbench.inputBindings[slot].playerId;
    if (slot == 0 && id.empty()) { logInActivePlayer(state); return; }
    kiki::native::ic::PlayerStore store;
    std::wstring error;
    if (!store.load(kiki::native::joinPath(state->paths.configDirectory,
            L"insider-connected-players.json"), &error)) {
        appendStatus(state, L"IC players could not be read: " + error);
        return;
    }
    const auto *player = store.find(kiki::native::utf8(id));
    if (!player) {
        appendStatus(state, L"Assign a saved player to IC Player " +
            std::to_wstring(slot + 1) + L" in Options > Keybindings.");
        return;
    }
    const auto identity = kiki::native::ic::identityOf(*player);
    if (identity.uuid.empty() || identity.loginCode.empty()) {
        appendStatus(state, L"The assigned IC player has no login identity. Check the Players window.");
        return;
    }
    queueLogin(state, identity);
}

/* Scans the active player's login code into the connected runtime, the same
 * action as the Players window's Log In button. */
void logInActivePlayer(AppState *state) {
    if (!state) return;
    const kiki::native::ic::Identity player =
        kiki::native::ic::activePlayerIdentity(state->paths);
    if (player.uuid.empty() || player.loginCode.empty()) {
        appendStatus(state,
                     L"The active player has no identity yet. Open Toolkit > Insider Connected > Players and choose Regenerate identity.");
        return;
    }
    queueLogin(state, player);
}

/* Opens the configured reader, and reopens it when the port changes. A
 * reader that is unplugged, asleep, or still in keyboard-wedge mode is the
 * ordinary state at startup, so it is retried on a slow cadence and
 * reported once rather than on every poll. */
void syncLoginScanner(AppState *state) {
    if (!state) return;
    const std::wstring port = state->workbench.loginScannerPort;
    const unsigned baud = state->workbench.loginScannerBaud;
    if (port != state->registeredLoginScannerPort ||
        baud != state->registeredLoginScannerBaud) {
        state->loginScanner.close();
        state->registeredLoginScannerPort = port;
        state->registeredLoginScannerBaud = baud;
        state->loginScannerReported = false;
        state->loginScannerRetryAt = 0;
    }
    if (port.empty() || state->loginScanner.isOpen()) return;
    const ULONGLONG now = GetTickCount64();
    if (state->loginScannerRetryAt && now < state->loginScannerRetryAt)
        return;
    state->loginScannerRetryAt = now + kLoginScannerRetryMilliseconds;
    std::wstring error;
    if (!state->loginScanner.open(port, baud, &error)) {
        if (!state->loginScannerReported) {
            appendStatus(state, L"Login scanner unavailable: " + error);
            state->loginScannerReported = true;
        }
        return;
    }
    appendStatus(state, L"Login scanner listening on " + port + L".");
    state->loginScannerReported = false;
}

/* Drains the reader on the window timer. Only the newest scan is acted on:
 * a queue of logins would race the game, and the last badge presented is
 * the player who is actually there. */
void serviceLoginScanner(AppState *state) {
    if (!state || !state->loginScanner.isOpen()) return;
    std::vector<std::string> scans;
    std::wstring error;
    if (!state->loginScanner.poll(&scans, &error)) {
        appendStatus(state, error);
        state->loginScannerReported = true;
        return;
    }
    if (scans.empty()) return;
    logInScannedPlayer(state, scans.back());
}

}  // namespace kiki::gadget_app
