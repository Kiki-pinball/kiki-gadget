#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "RemoteSession.h"

#include "RemoteDiagnosticDecode.h"

#include <winsock2.h>

#include <chrono>
#include <limits>

namespace kiki::native::remote {

int Session::sendBytes(std::uintptr_t socket, std::string_view bytes) {
    const int result = send(static_cast<SOCKET>(socket), bytes.data(), static_cast<int>(bytes.size()), 0);
    if (result == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK) return 0;
    return result > 0 ? result : -1;
}

detail::WriteResult Session::tryWriteLocked(const std::string &line) {
    if (socket_ == noSocket || line.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
        return detail::WriteResult::Broken;
    return detail::writeFrame(line, [this](std::string_view remaining) {
        return writeBytes_(socket_, remaining);
    });
}

bool Session::sendLocked(const std::string &line, std::wstring *error) {
    if (!snapshot_.connected || socket_ == noSocket) {
        if (error) *error = L"Kiki is not attached to a VPX session.";
        return false;
    }
    const auto result = tryWriteLocked(line);
    if (result != detail::WriteResult::Sent) {
        // Explicit input is never silently dropped or replayed on a new
        // connection. Closing also releases held switches on the peer.
        const auto *reason = result == detail::WriteResult::Busy
            ? L"VPX could not accept the command. Reconnecting to release input."
            : L"The VPX control link closed while sending a command.";
        retireLocked(reason);
        if (error) *error = reason;
        return false;
    }
    if (error) error->clear();
    return true;
}

bool Session::requestSwitchInput(bool acquire, std::wstring *error) {
    std::lock_guard lock(snapshotMutex_);
    return sendLocked(ownershipCommand(acquire), error);
}

bool Session::sendSwitch(std::wstring_view manualId,
                         std::string_view action, int holdMilliseconds,
                         std::wstring *error) {
    std::lock_guard lock(snapshotMutex_);
    if (!snapshot_.connected || !snapshot_.ownsSwitchInput) {
        if (error)
            *error = snapshot_.connected
                ? L"The table owns switch input. Choose Control switches first."
                : L"Kiki is not attached to a VPX session.";
        return false;
    }
    return sendLocked(switchCommand(manualId, action, holdMilliseconds), error);
}

DiagnosticIdentity Session::diagnosticIdentityLocked(DiagnosticView view) const {
    const auto feature = detail::capability(view);
    if (!snapshot_.connected || feature.empty()) return {};
    bool control = false, available = false;
    for (const auto &name : snapshot_.capabilities) {
        if (name == L"advanced_control") control = true;
        if (std::wstring_view(name) == feature) available = true;
    }
    return {snapshot_.sessionGeneration, control && available};
}

DiagnosticIdentity Session::diagnosticIdentity(DiagnosticView view) const {
    std::lock_guard lock(snapshotMutex_);
    return diagnosticIdentityLocked(view);
}

DiagnosticPoll Session::pollDiagnostic(DiagnosticView view, std::uint64_t generation,
                                       std::uint64_t after, bool force) {
    std::lock_guard lock(snapshotMutex_);
    const auto active = diagnosticIdentityLocked(view);
    if (!active.supported || !generation || generation != active.generation) return {};
    return diagnostics_.poll(view, generation, after, force, detail::Diagnostics::Clock::now());
}

void Session::invalidateDiagnostic(DiagnosticView view) {
    if (detail::capability(view).empty()) return;
    std::lock_guard lock(snapshotMutex_);
    diagnostics_.reset(view);
}

bool Session::serviceDiagnostics(const Connection &connection) {
    std::lock_guard lock(snapshotMutex_);
    if (!current(connection) || socket_ == noSocket) return false;
    if (!snapshot_.connected) return true;  // Still waiting for hello.
    const bool valid = diagnostics_.service(
        detail::Diagnostics::Clock::now(), nextRequestId_,
        [this](const detail::Diagnostics::Request &request) {
            const auto parameters = request.read == detail::Read::Events
                ? "{\"after_sequence\":" + std::to_string(request.after) + "}" : "{}";
            return tryWriteLocked(runtimeRequestCommand(
                request.id, detail::operation(request.read), parameters));
        });
    if (!valid) retireLocked(L"The VPX control link closed during a diagnostic request.");
    return valid;
}

bool Session::runtimeRequest(std::string_view operation,
                             std::string_view parametersJson,
                             std::string *resultJson,
                             std::wstring *error,
                             std::uint64_t expectedGeneration) {
    const bool playerLogin = operation == "set_player_identity" || operation == "queue_qr_scan";
    std::unique_lock lock(snapshotMutex_);
    if (!snapshot_.connected ||
        (expectedGeneration && expectedGeneration != snapshot_.sessionGeneration)) {
        if (error) *error = L"The VPX session changed. Refresh before trying again.";
        return false;
    }
    if (!resultJson || !(snapshot_.supports(L"advanced_control") ||
                        (playerLogin && snapshot_.supports(L"qr_scan_input")))) {
        if (error) *error = L"This VPX session does not allow advanced requests.";
        return false;
    }
    const auto id = nextRequestId_++;
    const auto line = runtimeRequestCommand(id, operation, parametersJson);
    responses_.emplace(id, PendingResponse{});
    if (!sendLocked(line, error)) {
        responses_.erase(id);
        return false;
    }
    // Any old list, including a reply still being decoded, predates this
    // explicit action. A later read goes over the same ordered stream.
    if (operation == "checkpoint_save" || operation == "checkpoint_drop" ||
        operation == "checkpoint_load")
        diagnostics_.reset(DiagnosticView::Checkpoints);

    // Only synchronous, explicit commands use this wait. It releases the
    // mutex so switch input, disconnect and incoming responses can proceed.
    const bool answered = responseReady_.wait_for(lock, std::chrono::seconds(5), [&] {
        return responses_.at(id).ready;
    });
    auto response = std::move(responses_.at(id));
    responses_.erase(id);
    lock.unlock();
    if (!answered || !response.ok) {
        if (error) *error = answered ? response.error : L"The VPX advanced request timed out.";
        return false;
    }
    *resultJson = std::move(response.result);
    if (error) error->clear();
    return true;
}

void Session::handleRuntimeResponse(const json::Value &message) {
    std::uint64_t id = 0;
    const auto *field = message.find("request_id");
    if (!field || !field->unsignedInteger(&id) || !id) return;

    detail::Diagnostics::Request request{};
    bool diagnostic;
    {
        std::lock_guard lock(snapshotMutex_);
        diagnostic = diagnostics_.find(id, request);
        if (!diagnostic && responses_.find(id) == responses_.end()) return;
    }
    const auto *result = message.find("result");
    // Explicit commands historically accept an empty success acknowledgement.
    const bool ok = detail::fieldBoolean(message, "ok") && (result || !diagnostic);
    std::wstring error;
    if (!ok) {
        error = detail::fieldString(message, "error");
        if (error.empty()) error = L"The VPX request failed or returned no result.";
    }
    if (diagnostic) {
        DiagnosticData data;
        if (ok) data = detail::decodeRead(request, *result);
        else data.error = std::move(error);
        std::lock_guard lock(snapshotMutex_);
        diagnostics_.complete(id, std::move(data), detail::Diagnostics::Clock::now());
        return;
    }
    PendingResponse response;
    response.ready = true;
    response.ok = ok;
    if (ok && result) response.result = json::encode(*result, 0);
    if (!ok) response.error = std::move(error);
    std::lock_guard lock(snapshotMutex_);
    auto found = responses_.find(id);
    if (found == responses_.end() || found->second.ready) return;
    found->second = std::move(response);
    responseReady_.notify_all();
}

}  // namespace kiki::native::remote
