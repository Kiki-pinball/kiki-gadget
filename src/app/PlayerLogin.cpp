#include "KikiGadgetOperations.h"
#include "modules/runtime/engine/Engine.h"
#include "modules/runtime/sessions/advanced/AdvancedSession.h"

#include "modules/diagnostics/ic_player/PlayerScan.h"
#include "modules/diagnostics/ic_player/PlayerAction.h"

#include <cwctype>
#include <string>
#include <vector>

namespace kiki::gadget_app {
namespace {

/* The one place a login is queued, shared by the hotkey and the scanner. */
void queueLogin(AppState *state, const kiki::native::ic::Identity &player) {
    // Resolve the requested UUID at scan time. A scan never changes the default.
    appendStatus(state, state->workspaceWindows.actOnPlayer(
        kiki::native::ic_player_window::PlayerAction::Login, player.uuid));
}

/* Logs in the player a scan names. The scanned text is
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
    const kiki::native::ic::Identity identity =
        kiki::native::ic::identityOf(*player);
    if (identity.uuid.empty() || identity.loginCode.empty()) {
        appendStatus(state,
                     L"The scanned player has no identity yet. Open Toolkit > Insider Connected > Players and choose Regenerate identity.");
        return;
    }
    queueLogin(state, identity);
}

// An empty assignment follows the active player preference. A shortcut
// explicitly pinned to an account must never fall through to a local scan.
bool handleWebsiteLogin(AppState *state,const std::wstring &assignment) {
    const bool pinned=!assignment.empty();
#ifdef KIKI_IC_MODE
    native::advanced_session::Session session(state->runtime.get(), &state->remoteSession);
    if (session.localRuntime()) {
        if (pinned) appendStatus(state,L"Run ROM is for testing. Use a supported table for Kiki IC.");
        return pinned;
    }
    engine::Engine host;
    std::string reason;
    const auto path=state->probe.ready ? state->probe.path : state->setupSelections.selectedRuntimeLibrary;
    auto mode=engine::record<kiki_host_ic_pair_state>();
    if (path.empty() || !host.load(path,reason) || host.api().ic_pair(KIKI_IC_MODE,nullptr,&mode)) {
        appendStatus(state,L"Cannot read your Player Login preference. Check the runtime.");
        return true;
    }
    if (!mode.seconds) {
        if (pinned) appendStatus(state,L"Resume Kiki IC to use this profile.");
        return pinned;
    }
    auto account=engine::record<kiki_host_ic_pair_state>();
    if (host.api().ic_pair(KIKI_IC_PROFILE,nullptr,&account) || !*account.uuid) {
        appendStatus(state,L"Connect a profile in Insider Connected first.");
    } else if (pinned && assignment!=native::bindings::websitePlayer(native::wide(account.uuid))) {
        appendStatus(state,L"This key belongs to another profile. Choose a player in Insider Connected.");
    } else {
        std::wstring error;
        appendStatus(state,session.queueQrScan(account.uuid,&error) ? L"Kiki IC login sent." :
            error.empty() ? L"Start a supported table to log in." : error);
    }
    return true;
#else
    if (pinned) appendStatus(state,L"Use a compatible Kiki runtime for this profile.");
    return pinned;
#endif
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
    if (native::bindings::isWebsitePlayer(id)) { handleWebsiteLogin(state,id); return; }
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
    if (handleWebsiteLogin(state,{})) return;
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

// One request per poll. Never replay the other scans into a later turn.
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
    logInScannedPlayer(state, scans.front());
}

}  // namespace kiki::gadget_app
