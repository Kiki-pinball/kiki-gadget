#include "AdvancedSession.h"
#include "AdvancedSessionJson.h"

#include <utility>

namespace kiki::native::advanced_session {

State Session::state() const {
    State result;
    if (localRuntime_ && localRuntime_->running()) {
        result.mode = Mode::LocalRuntime;
        result.profile = localRuntime_->profileId();
        result.status = localRuntime_->stateText();
        result.generation = localRuntime_->sessionId();
        if (localRuntime_->checkpointsAvailable()) result.capabilities.insert(Checkpoints);
        if (localRuntime_->scenarioEvidenceAvailable()) result.capabilities.insert(ScenarioEvidence);
        if (localRuntime_->guestSystemAvailable()) {
            result.capabilities.insert(GuestSystem);
            result.capabilities.insert(GuestMemoryWrite);
        }
        if (localRuntime_->insiderConnectedEventsAvailable())
            result.capabilities.insert(InsiderConnectedEvents);
        if (localRuntime_->qrScanAvailable()) result.capabilities.insert(QrScanInput);
        return result;
    }
    if (attachedVpx_) {
        const remote::Snapshot remote = attachedVpx_->connectionState();
        if (remote.connected) {
            result.mode = Mode::AttachedVpx;
            result.profile = remote.profile;
            result.status = remote.status;
            result.capabilities = remote.capabilities;
            result.generation = remote.sessionGeneration;
        }
    }
    return result;
}

State Session::identity() const {
    State result;
    if (RuntimeHost *local = localRuntime()) {
        result.mode = Mode::LocalRuntime;
        result.profile = local->profileId();
        result.generation = local->sessionId();
    } else if (attachedVpx_) {
        const auto remote = attachedVpx_->connectionState();
        if (remote.connected) {
            result.mode = Mode::AttachedVpx;
            result.profile = remote.profile;
            result.generation = remote.sessionGeneration;
        }
    }
    return result;
}

RuntimeHost *Session::localRuntime() const {
    return localRuntime_ && localRuntime_->observedRunning() ? localRuntime_ : nullptr;
}

remote::Session *Session::attachedVpx() const {
    if (localRuntime()) return nullptr;
    return attachedVpx_ && attachedVpx_->connectionState().connected ? attachedVpx_ : nullptr;
}

bool Session::setSwitch(const std::wstring &manualId, bool closed,
                        std::wstring *error) const {
    if (RuntimeHost *local = localRuntime())
        return local->setSwitch(manualId, closed, error);
    remote::Session *remote = attachedVpx();
    if (!remote) {
        if (error) *error = L"Start a local ROM or attach to VPX first.";
        return false;
    }
    return remote->sendSwitch(manualId, closed ? "down" : "up", 0, error);
}

bool Session::queueQrScan(const std::string &payload,
                          std::wstring *error) const {
    if (RuntimeHost *local = localRuntime())
        return local->queueQrScan(payload, error);
    remote::Session *remote = attachedVpx();
    if (!remote || !state().supports(QrScanInput)) {
        if (error)
            *error = L"The active session does not accept QR scanner input.";
        return false;
    }
    json::Value::Object parameters;
    parameters.emplace("payload", json::Value(payload));
    std::string result;
    return remote->runtimeRequest(
        "queue_qr_scan", json::encode(json::Value(std::move(parameters)), 0),
        &result, error);
}

bool Session::setPlayerIdentity(const std::string &playerUuid,
                                const std::string &playerName,
                                std::wstring *error,
                                const std::string &playerAvatar,
                                const std::string &playerColor) const {
    if (RuntimeHost *local = localRuntime())
        return local->setPlayerIdentity(playerUuid, playerName, error,
                                        playerAvatar, playerColor);
    remote::Session *remote = attachedVpx();
    if (!remote) {
        if (error) *error = L"Start a local ROM or attach to VPX first.";
        return false;
    }
    json::Value::Object parameters;
    parameters.emplace("player_uuid", json::Value(playerUuid));
    parameters.emplace("player_name", json::Value(playerName));
    std::string result;
    return remote->runtimeRequest(
        "set_player_identity",
        json::encode(json::Value(std::move(parameters)), 0), &result, error);
}

bool Session::logInPlayer(const std::string &playerUuid,
                          const std::string &playerName,
                          const std::string &payload,
                          std::wstring *error,
                          const std::string &playerAvatar,
                          const std::string &playerColor) const {
    if (RuntimeHost *local = localRuntime()) {
        /* A runtime without live identity replacement can still accept the QR
         * scan and authenticate its startup identity. */
        std::wstring ignored;
        if (!local->setPlayerIdentity(playerUuid, playerName, &ignored,
                                      playerAvatar, playerColor) &&
            local->playerIdentityUpdateAvailable()) {
            if (error) *error = ignored;
            return false;
        }
        return local->queueQrScan(payload, error);
    }
    if (attachedVpx()) {
        // The live connection identifies the destination. A library selection
        // may describe another version and must not redirect or block a scan.
        std::wstring ignored;
        setPlayerIdentity(playerUuid, playerName, &ignored,
                          playerAvatar, playerColor);
        return queueQrScan(payload, error);
    }
    if (error)
        *error = L"Gadget is not connected to a running game. Start a game or connect to VPX before logging in.";
    return false;
}

bool Session::switchInventory(std::vector<SwitchInventoryEntry> *switches,
                              std::wstring *error) const {
    if (!switches) {
        if (error) *error = L"A switch inventory destination is required.";
        return false;
    }
    switches->clear();
    if (RuntimeHost *local = localRuntime()) {
        std::vector<RuntimeSwitchState> localSwitches;
        if (!local->switchStates(&localSwitches, error)) return false;
        switches->reserve(localSwitches.size());
        for (const auto &entry : localSwitches)
            switches->push_back({entry.manualId, entry.name});
        return true;
    }
    remote::Session *attached = attachedVpx();
    if (!attached) {
        if (error) *error = L"Start a local ROM or attach to VPX first.";
        return false;
    }
    const remote::Snapshot snapshot = attached->snapshot();
    switches->reserve(snapshot.switches.size());
    for (const auto &entry : snapshot.switches)
        switches->push_back({
            !entry.manualId.empty() ? entry.manualId : entry.key,
            !entry.name.empty() ? entry.name : entry.key});
    return true;
}

}  // namespace kiki::native::advanced_session
