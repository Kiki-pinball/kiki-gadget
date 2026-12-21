#include "AdvancedSession.h"

#include "AdvancedSessionJson.h"

namespace kiki::native::advanced_session {
namespace {

bool checkpointRequest(remote::Session *remote, std::string_view operation,
                       const std::wstring &name, std::wstring *error) {
    if (!remote) return false;
    const std::string parameters = "{\"name\":\"" + utf8(name) + "\"}";
    std::string result;
    return remote->runtimeRequest(operation, parameters, &result, error);
}

}  // namespace

std::vector<std::wstring> Session::checkpointNames(std::wstring *error) const {
    if (RuntimeHost *local = localRuntime()) return local->checkpointNames();
    std::vector<std::wstring> names;
    remote::Session *remote = attachedVpx();
    std::string result;
    json::Value root;
    if (!remote ||
        !remote->runtimeRequest("checkpoint_list", "{}", &result, error) ||
        !detail::parseResult(result, &root, error) || !root.isArray())
        return names;
    for (const json::Value &name : root.array())
        if (name.isString()) names.push_back(wide(name.string()));
    return names;
}

bool Session::saveCheckpoint(const std::wstring &name,
                             std::wstring *error) const {
    if (RuntimeHost *local = localRuntime())
        return local->saveCheckpoint(name, error);
    return checkpointRequest(attachedVpx(), "checkpoint_save", name, error);
}

bool Session::restoreCheckpoint(const std::wstring &name,
                                std::wstring *error) const {
    if (RuntimeHost *local = localRuntime())
        return local->restoreCheckpoint(name, error);
    return checkpointRequest(attachedVpx(), "checkpoint_load", name, error);
}

bool Session::dropCheckpoint(const std::wstring &name,
                             std::wstring *error) const {
    if (RuntimeHost *local = localRuntime())
        return local->dropCheckpoint(name, error);
    return checkpointRequest(attachedVpx(), "checkpoint_drop", name, error);
}

bool Session::insiderConnectedEvents(
    std::uint64_t afterSequence, std::vector<RuntimeIcEvent> *events,
    std::uint64_t *latestSequence, std::uint64_t *droppedBeforeSequence,
    std::wstring *error) const {
    if (RuntimeHost *local = localRuntime())
        return local->insiderConnectedEvents(
            afterSequence, events, latestSequence, droppedBeforeSequence,
            error);
    remote::Session *remote = attachedVpx();
    if (!remote || !events || !latestSequence || !droppedBeforeSequence) {
        if (error) *error = L"No Insider Connected event stream is attached.";
        return false;
    }
    const std::string parameters = "{\"after_sequence\":" +
        std::to_string(afterSequence) + "}";
    std::string result;
    if (!remote->runtimeRequest(
            "insider_connected_events", parameters, &result, error))
        return false;
    json::Value root;
    if (!detail::parseResult(result, &root, error) || !root.isObject())
        return false;
    *latestSequence = detail::unsignedField(root, "latest_sequence");
    *droppedBeforeSequence =
        detail::unsignedField(root, "dropped_before_sequence");
    const json::Value *items = root.find("events");
    if (!items || !items->isArray()) return false;
    events->clear();
    for (const json::Value &item : items->array()) {
        RuntimeIcEvent event;
        event.sequence = detail::unsignedField(item, "sequence");
        event.uptimeMicroseconds = detail::unsignedField(item, "uptime_us");
        event.outgoing = detail::stringField(item, "direction") == L"out";
        const json::Value *truncated = item.find("truncated");
        event.truncated = truncated && truncated->isBoolean() &&
                          truncated->boolean();
        event.httpStatus =
            static_cast<int>(detail::unsignedField(item, "http_code"));
        event.bodyBytes =
            static_cast<std::uint32_t>(detail::unsignedField(item, "bytes"));
        event.method = detail::stringField(item, "method");
        event.url = detail::stringField(item, "url");
        event.contentType = detail::stringField(item, "content_type");
        event.body = detail::stringField(
            item, event.outgoing ? "req_body" : "resp_body");
        events->push_back(std::move(event));
    }
    if (error) error->clear();
    return true;
}

}  // namespace kiki::native::advanced_session
