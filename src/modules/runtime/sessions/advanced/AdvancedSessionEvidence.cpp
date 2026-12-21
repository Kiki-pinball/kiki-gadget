#include "AdvancedSession.h"

#include "AdvancedSessionJson.h"
#include "../remote/RemoteDiagnosticDecode.h"

namespace kiki::native::advanced_session {
namespace {

bool checkpointRequest(remote::Session *peer, std::string_view operation,
                       const std::wstring &name, std::wstring *error,
                       std::uint64_t generation) {
    if (!peer) {
        if (error) *error = L"The active session changed. Refresh the checkpoint list.";
        return false;
    }
    const std::string parameters = "{\"name\":\"" + utf8(name) + "\"}";
    std::string result;
    return peer->runtimeRequest(operation, parameters, &result, error, generation);
}

}  // namespace

std::vector<std::wstring> Session::checkpointNames(std::wstring *error) const {
    if (RuntimeHost *local = localRuntime()) return local->checkpointNames();
    remote::Session *peer = attachedVpx();
    if (!peer) {
        if (error) *error = L"No VPX checkpoint session is attached.";
        return {};
    }
    std::string result;
    json::Value root;
    if (!peer->runtimeRequest("checkpoint_list", "{}", &result, error, expectedGeneration_) ||
        !detail::parseResult(result, &root, error)) return {};
    remote::DiagnosticData data;
    if (!remote::detail::decodeCheckpoints(root, data)) {
        if (error) *error = L"VPX returned an invalid checkpoint list.";
        return {};
    }
    return std::move(data.checkpoints);
}

bool Session::saveCheckpoint(const std::wstring &name,
                             std::wstring *error) const {
    if (RuntimeHost *local = localRuntime())
        return local->saveCheckpoint(name, error);
    return checkpointRequest(attachedVpx(), "checkpoint_save", name, error, expectedGeneration_);
}

bool Session::restoreCheckpoint(const std::wstring &name,
                                std::wstring *error) const {
    if (RuntimeHost *local = localRuntime())
        return local->restoreCheckpoint(name, error);
    return checkpointRequest(attachedVpx(), "checkpoint_load", name, error, expectedGeneration_);
}

bool Session::dropCheckpoint(const std::wstring &name,
                             std::wstring *error) const {
    if (RuntimeHost *local = localRuntime())
        return local->dropCheckpoint(name, error);
    return checkpointRequest(attachedVpx(), "checkpoint_drop", name, error, expectedGeneration_);
}

bool Session::insiderConnectedEvents(
    std::uint64_t afterSequence, std::vector<RuntimeIcEvent> *events,
    std::uint64_t *latestSequence, std::uint64_t *droppedBeforeSequence,
    std::wstring *error) const {
    if (RuntimeHost *local = localRuntime())
        return local->insiderConnectedEvents(
            afterSequence, events, latestSequence, droppedBeforeSequence,
            error);
    remote::Session *peer = attachedVpx();
    if (!peer || !events || !latestSequence || !droppedBeforeSequence) {
        if (error) *error = L"No Insider Connected event stream is attached.";
        return false;
    }
    const std::string parameters = "{\"after_sequence\":" +
        std::to_string(afterSequence) + "}";
    std::string result;
    if (!peer->runtimeRequest(
            "insider_connected_events", parameters, &result, error, expectedGeneration_))
        return false;
    json::Value root;
    remote::DiagnosticData data;
    if (!detail::parseResult(result, &root, error)) return false;
    if (!remote::detail::decodeEvents(root, afterSequence, data)) {
        if (error) *error = L"VPX returned an invalid Insider Connected event page.";
        return false;
    }
    *latestSequence = data.latest;
    *droppedBeforeSequence = data.droppedBefore;
    *events = std::move(data.events);
    if (error) error->clear();
    return true;
}

}  // namespace kiki::native::advanced_session
