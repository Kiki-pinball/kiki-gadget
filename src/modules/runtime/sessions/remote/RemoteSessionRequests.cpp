#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "RemoteSession.h"

#include "RemoteProtocolFields.h"

#include <winsock2.h>

#include <chrono>

namespace kiki::native::remote {

bool Session::sendLine(const std::string &line, std::wstring *error) {
    std::lock_guard lock(sendMutex_);
    const SOCKET socket = static_cast<SOCKET>(socket_.load());
    if (socket == INVALID_SOCKET) {
        if (error) *error = L"Kiki is not attached to a VPX session.";
        return false;
    }
    std::size_t sent = 0;
    while (sent < line.size()) {
        const int result = send(socket, line.data() + sent,
                                static_cast<int>(line.size() - sent), 0);
        if (result <= 0) {
            if (error) *error = L"The VPX control link closed.";
            return false;
        }
        sent += static_cast<std::size_t>(result);
    }
    if (error) error->clear();
    return true;
}

bool Session::requestSwitchInput(bool acquire, std::wstring *error) {
    const Snapshot current = snapshot();
    if (!current.connected) {
        if (error) *error = L"Kiki is not attached to a VPX session.";
        return false;
    }
    return sendLine(ownershipCommand(acquire), error);
}

bool Session::sendSwitch(std::wstring_view manualId,
                         std::string_view action, int holdMilliseconds,
                         std::wstring *error) {
    const Snapshot current = snapshot();
    if (!current.connected || !current.ownsSwitchInput) {
        if (error)
            *error = current.connected
                ? L"The table owns switch input. Choose Control switches first."
                : L"Kiki is not attached to a VPX session.";
        return false;
    }
    return sendLine(
        switchCommand(manualId, action, holdMilliseconds), error);
}

bool Session::runtimeRequest(std::string_view operation,
                             std::string_view parametersJson,
                             std::string *resultJson,
                             std::wstring *error) {
    const auto current = snapshot();
    const bool playerLogin = operation == "set_player_identity" ||
                             operation == "queue_qr_scan";
    if (!resultJson || !(current.supports(L"advanced_control") ||
                        (playerLogin && current.supports(L"qr_scan_input")))) {
        if (error)
            *error = L"This VPX session does not allow advanced requests.";
        return false;
    }
    const std::uint64_t requestId = nextRequestId_.fetch_add(1);
    {
        std::lock_guard lock(responseMutex_);
        responses_[requestId] = {};
    }
    std::wstring sendError;
    if (!sendLine(
            runtimeRequestCommand(requestId, operation, parametersJson),
            &sendError)) {
        std::lock_guard lock(responseMutex_);
        responses_.erase(requestId);
        if (error) *error = sendError;
        return false;
    }
    std::unique_lock lock(responseMutex_);
    const bool answered = responseReady_.wait_for(
        lock, std::chrono::seconds(5), [&] {
            const auto found = responses_.find(requestId);
            return found == responses_.end() || found->second.ready;
        });
    auto found = responses_.find(requestId);
    if (!answered || found == responses_.end()) {
        responses_.erase(requestId);
        if (error) *error = L"The VPX advanced request timed out.";
        return false;
    }
    PendingResponse response = std::move(found->second);
    responses_.erase(found);
    if (!response.ok) {
        if (error) *error = response.error;
        return false;
    }
    *resultJson = std::move(response.result);
    if (error) error->clear();
    return true;
}

bool Session::handleRuntimeResponse(std::string_view line) {
    json::Value message;
    std::string parseError;
    if (!json::parse(line, &message, &parseError,
                     detail::kMaximumLineBytes) ||
        !message.isObject() ||
        detail::fieldString(message, "type") != L"runtime_response")
        return false;
    std::uint64_t requestId = 0;
    const json::Value *id = message.find("request_id");
    if (!id || !id->unsignedInteger(&requestId)) return true;
    std::lock_guard lock(responseMutex_);
    auto found = responses_.find(requestId);
    if (found == responses_.end()) return true;
    found->second.ready = true;
    found->second.ok = detail::fieldBoolean(message, "ok");
    if (found->second.ok) {
        if (const json::Value *result = message.find("result"))
            found->second.result = json::encode(*result, 0);
    } else {
        found->second.error = detail::fieldString(message, "error");
    }
    responseReady_.notify_all();
    return true;
}

}  // namespace kiki::native::remote
