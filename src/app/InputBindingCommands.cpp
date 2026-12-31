#include "KikiGadgetOperations.h"
#include "modules/diagnostics/ic_player/IcPlayerStore.h"
#include "modules/game_library/workbench/VpxPairing.h"
#include "modules/launchpad/controls/VpxPlayerKeys.h"

namespace kiki::gadget_app {

namespace {
namespace shortcuts = native::bindings::vpx;

bool foregroundHandlesPlayerKeys() {
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    if (!pid || pid == GetCurrentProcessId()) return false;
    const auto name = L"Local\\Kiki.IC.PlayerKeys." + std::to_wstring(pid);
    const auto owner = OpenEventW(SYNCHRONIZE, FALSE, name.c_str());
    if (!owner) return false;
    CloseHandle(owner);
    return true;
}

std::filesystem::path playerKeysIni(AppState *state) {
    const std::filesystem::path main(vpxSettingsIniPath(state));
    if (!main.is_absolute()) return {};
    return main.parent_path() / L"kiki" / L"player-keys.ini";
}

bool roster(AppState *state, native::ic::PlayerStore &players) {
    return players.load(native::joinPath(state->paths.configDirectory, L"insider-connected-players.json"));
}

std::wstring exportKey(AppState *state, const std::filesystem::path &ini, size_t slot,
                       const native::bindings::Assignment &binding) {
    const auto keyboard = native::bindings::decode(binding.keyboard);
    const auto controller = native::bindings::decode(binding.gamepad);
    shortcuts::Shortcut key;
    key.scan = shortcuts::scancode(keyboard.code);
    if (!binding.keyboard.empty() && !key.scan) return L"VPX cannot use this key. Choose a different shortcut.";
    key.modifiers = keyboard.modifiers;
    key.button = controller.device * 32 + controller.code;
    if (key.assigned()) {
        if (binding.playerId.empty()) {
            // Until a player is chosen, keep the pending input in Gadget only.
            if (slot) return shortcuts::write(ini, slot, {});
            key.kind = L"default";
            key.uuid = L"-";
        } else if (native::bindings::isWebsitePlayer(binding.playerId)) {
            key.kind = L"ic";
            key.uuid = binding.playerId.substr(3);
        } else {
            native::ic::PlayerStore players;
            if (!roster(state, players)) return L"Cannot read local players.";
            const auto *player = players.find(native::utf8(binding.playerId));
            if (!player) return L"Choose a saved local player.";
            key.kind = L"local";
            key.uuid = native::wide(native::ic::identityOf(*player).uuid);
        }
    }
    return shortcuts::write(ini, slot, key);
}
} // namespace

std::wstring savePlayerKey(AppState *state, size_t slot, const native::bindings::Assignment &binding) {
    if (slot >= 4) return L"Choose a player key from 1 to 4.";
    auto next = state->workbench;
    auto &target = next.inputBindings[slot];
    target.playerId = binding.playerId;
    target.gamepad = binding.gamepad;
    if (slot) target.keyboard = binding.keyboard;
    else next.loginHotkey = binding.keyboard;
    const auto error = exportKey(state, playerKeysIni(state), slot, binding);
    if (!error.empty()) return error;
    state->workbench.inputBindings[slot] = target;
    if (!slot) state->workbench.loginHotkey = next.loginHotkey;
    std::wstring saveError;
    if (!native::workbench::saveSettings(state->paths, next, &saveError))
        return L"Could not save Gadget settings. " + saveError;
    return {};
}

void syncVpxPlayers(AppState *state) {
    namespace wb = native::workbench;
    const auto ini = playerKeysIni(state);
    if (ini.empty()) return;
    auto &settings = state->workbench;
    const auto update = wb::applyVpxPairing(state->paths.configFile,
        settings.insiderConnectedEnabled, wb::latestVpxPairing(ini.wstring()));
    if (update == wb::PairingUpdate::Failed)
        state->log.write(L"[ic] Could not save the player login default after VPX pairing.");
    else if (update == wb::PairingUpdate::Enabled)
        state->log.write(L"[ic] Enabled player login by default after VPX pairing.");

    native::ic::PlayerStore players;
    bool loaded = false;
    for (size_t slot=0; slot<4; ++slot) {
        auto &target = settings.inputBindings[slot];
        auto &keyboard = slot ? target.keyboard : settings.loginHotkey;
        const auto saved = shortcuts::read(ini, slot);
        if (!saved) {
            // Seed existing custom assignments only. Never bind Gadget's factory "6" by surprise.
            if ((!slot || !target.playerId.empty()) && (!target.gamepad.empty() ||
                (!keyboard.empty() && (slot || keyboard != L"6" || !target.playerId.empty())))) {
                auto existing = target;
                existing.keyboard = keyboard;
                const auto error = exportKey(state, ini, slot, existing);
                if (!error.empty()) state->log.write(L"[ic] " + error);
            }
            continue;
        }
        const auto &key = *saved;
        if (!key.assigned()) {
            if (slot && target.playerId.empty()) continue;
            if (!keyboard.empty() || !target.gamepad.empty()) target.playerId.clear();
            keyboard.clear();
            target.gamepad.clear();
            continue;
        }
        const unsigned vk = shortcuts::virtualKey(key.scan);
        keyboard = native::bindings::encode({L'K', 0, vk, key.modifiers});
        target.gamepad = key.button ? native::bindings::encode({L'J', (key.button-1)/32, (key.button-1)%32+1, 0}) : L"";
        if (key.kind == L"ic") target.playerId = native::bindings::websitePlayer(key.uuid);
        else if (key.kind == L"default") target.playerId.clear();
        else {
            if (!loaded) loaded = roster(state, players);
            // Never fall through to the cabinet owner if a local player was removed.
            target.playerId = L"missing:" + key.uuid;
            for (const auto &player : players.players()) {
                if (native::wide(native::ic::identityOf(player).uuid) == key.uuid) {
                    target.playerId = native::wide(player.text("id"));
                    break;
                }
            }
        }
    }
}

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
        if (bindings::decode(keyboard) == input || bindings::decode(assignment.gamepad) == input) {
            if (index < 4 && foregroundHandlesPlayerKeys()) {
                // Keep Gadget's unexported factory shortcut working with a blank VPX setup.
                if (index || keyboard != L"6" || !assignment.playerId.empty() || !assignment.gamepad.empty()) continue;
                const auto ini = playerKeysIni(state);
                bool claimed = false;
                for (size_t i=0; i<4; ++i) {
                    const auto key = shortcuts::read(ini, i);
                    if (key && (!i || key->scan == 35)) claimed = true;
                }
                if (claimed) continue;
            }
            PostMessageW(state->window, kLoginKeyMessage, index, 0);
        }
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
