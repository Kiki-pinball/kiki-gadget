#include "AdvancedSession.h"

#include "AdvancedSessionJson.h"

#include <utility>

namespace kiki::native::advanced_session {

using detail::parseResult;
using detail::stringField;
using detail::unsignedField;

bool Session::startDiagnostics(StartDiagnostics *diagnostics,
                               std::wstring *error) const {
    if (!diagnostics) return false;
    *diagnostics = {};
    if (RuntimeHost *local = localRuntime()) {
        RuntimeStartDiagnostics source;
        if (!local->startDiagnostics(&source, error)) return false;
        diagnostics->validFields = source.validFields;
        diagnostics->phaseMask = source.phaseMask;
        for (const RuntimeBallDeviceCount &device : source.devices)
            diagnostics->devices.push_back(
                {device.index, device.count, device.name});
        return true;
    }
    remote::Session *attached = attachedVpx();
    if (!attached) return false;
    std::string result;
    if (!attached->runtimeRequest(
            "start_diagnostics", "{}", &result, error))
        return false;
    json::Value root;
    if (!parseResult(result, &root, error) || !root.isObject()) return false;
    diagnostics->validFields =
        static_cast<std::uint32_t>(unsignedField(root, "valid_fields"));
    diagnostics->phaseMask =
        static_cast<std::uint32_t>(unsignedField(root, "phase_mask"));
    const json::Value *devices = root.find("devices");
    if (!devices || !devices->isArray()) return false;
    for (const json::Value &device : devices->array())
        diagnostics->devices.push_back({
            static_cast<std::uint32_t>(unsignedField(device, "index")),
            static_cast<std::uint32_t>(unsignedField(device, "count")),
            stringField(device, "name")});
    return true;
}

bool Session::scenarioHealth(ScenarioHealth *health,
                             std::wstring *error) const {
    if (!health) return false;
    *health = {};
    if (RuntimeHost *local = localRuntime()) {
        RuntimeScenarioHealth source;
        if (!local->scenarioHealth(&source, error)) return false;
        health->conclusive = source.conclusive;
        health->losses = std::move(source.losses);
        return true;
    }
    remote::Session *attached = attachedVpx();
    if (!attached) return false;
    std::string result;
    if (!attached->runtimeRequest("scenario_health", "{}", &result, error))
        return false;
    json::Value root;
    if (!parseResult(result, &root, error) || !root.isObject()) return false;
    static constexpr const char *fields[] = {
        "dropped_input_transitions", "dropped_output_events",
        "dropped_coil_events", "audio_overrun_frames",
        "display_dropped_frames", "display_renderer_errors",
        "video_dropped_queue", "video_dropped_backend",
        "video_dropped_tokens", "video_decode_errors",
        "node_observation_drops", "node_resynchronization_required"};
    for (const char *field : fields) {
        const std::uint64_t value = unsignedField(root, field);
        if (value)
            health->losses.push_back(
                wide(field) + L"=" + std::to_wstring(value));
    }
    health->conclusive = true;
    return true;
}

bool Session::profileProbe(const std::wstring &tag, ProfileProbe *probe,
                           std::wstring *error) const {
    if (!probe) return false;
    *probe = {};
    if (RuntimeHost *local = localRuntime()) {
        RuntimeProfileProbe source;
        if (!local->profileProbe(tag, &source, error)) return false;
        probe->conclusive = source.conclusive;
        probe->found = source.found;
        probe->valid = source.valid;
        probe->value = source.value;
        probe->label = std::move(source.label);
        return true;
    }
    remote::Session *attached = attachedVpx();
    if (!attached) return false;
    const std::string parameters = "{\"tag\":\"" + utf8(tag) + "\"}";
    std::string result;
    if (!attached->runtimeRequest(
            "profile_probe", parameters, &result, error))
        return false;
    json::Value root;
    if (!parseResult(result, &root, error) || !root.isObject()) return false;
    probe->conclusive = true;
    const json::Value *found = root.find("found");
    const json::Value *valid = root.find("valid");
    probe->found = found && found->boolean();
    probe->valid = valid && valid->boolean();
    probe->value =
        static_cast<std::uint32_t>(unsignedField(root, "value"));
    probe->label = stringField(root, "label");
    return true;
}

bool Session::switchVisible(const std::wstring &manualId, bool *closed,
                            std::wstring *error) const {
    if (!closed) return false;
    if (RuntimeHost *local = localRuntime()) {
        std::vector<RuntimeSwitchState> switches;
        if (!local->switchStates(&switches, error)) return false;
        for (const auto &entry : switches) {
            if (_wcsicmp(entry.manualId.c_str(), manualId.c_str()) != 0) continue;
            if (!entry.stateKnown) break;
            *closed = entry.visibleClosed;
            return true;
        }
        if (error) *error = L"The switch has no known guest-visible state.";
        return false;
    }
    if (error) *error = L"Guest-visible switch assertions currently require a local ROM.";
    return false;
}

bool Session::switchDiagnosticsAvailable(
    const std::wstring &manualId, std::wstring *error) const {
    if (RuntimeHost *local = localRuntime())
        return local->switchDiagnosticsAvailable(manualId, error);
    remote::Session *attached = attachedVpx();
    if (!attached) return false;
    const std::string parameters =
        "{\"manual_id\":\"" + utf8(manualId) + "\"}";
    std::string result;
    return attached->runtimeRequest(
        "switch_diagnostics", parameters, &result, error);
}

}  // namespace kiki::native::advanced_session
