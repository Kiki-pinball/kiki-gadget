#include "RemoteSession.h"

#include "RemoteProtocolFields.h"
#include "CompiledSession.h"

#include <algorithm>
#include <cmath>

namespace kiki::native::remote {
namespace {

using detail::fieldBoolean;
using detail::fieldNumber;
using detail::fieldString;
using detail::fieldUnsigned;

bool validNative(const json::Value& value) {
    if (const auto* signal = value.find("native")) {
        if (!signal->isObject()) return false;
        const auto integer = [&](const char* key, uint64_t maximum, uint64_t* result) {
            const auto* field = signal->find(key);
            return field && field->unsignedInteger(result) && *result <= maximum;
        };
        uint64_t kind, controller, number, flags, time;
        const auto* level = signal->find("value");
        if (!integer("kind", 2, &kind) || !integer("controller", 4, &controller) ||
            !integer("number", 599, &number) || !integer("flags", 0, &flags) ||
            !integer("timestamp_us", UINT64_MAX, &time) || !level || !level->isNumber()) return false;
        if (!((kind == 1 && !controller && number < 512) || (kind == 2 && controller && number))) return false;
        const auto n = fieldNumber(*signal, "value");
        if (!std::isfinite(n) || n < 0 || n > (kind == 2 ? 16777215 : 255) || n != std::floor(n) || n != fieldNumber(value, "value")) return false;
    }
    if (value.isObject()) for (const auto& [key, child] : value.object()) {
        if (key != "native" && !validNative(child)) return false;
    }
    if (value.isArray()) for (const auto& child : value.array()) if (!validNative(child)) return false;
    return true;
}

void loadCapabilities(const json::Value &message, Snapshot *snapshot) {
    snapshot->capabilities.clear();
    const json::Value *values = message.find("capabilities");
    if (!values || !values->isArray()) return;
    for (const json::Value &value : values->array())
        if (value.isString())
            snapshot->capabilities.insert(wide(value.string()));
}

std::wstring deviceKey(const json::Value &event, std::wstring_view family) {
    const std::wstring manual = fieldString(event, "manual_id");
    if (!manual.empty()) return std::wstring(family) + L":" + manual;
    const auto address = fieldString(event, "address");
    if (!address.empty()) return std::wstring(family) + L":" + address;
    if (family != L"switch")
        return std::wstring(family) + L":" + std::to_wstring(fieldUnsigned(event, "slot")) +
            L":" + std::to_wstring(fieldUnsigned(event, "index"));
    std::int64_t runtimeId = 0;
    if (const json::Value *id = event.find("sw_id");
        id && id->integer(&runtimeId) && runtimeId)
        return std::wstring(family) + L":id:" + std::to_wstring(runtimeId);
    std::int64_t channel = 0, bit = 0;
    if (const json::Value *value = event.find("channel"))
        value->integer(&channel);
    if (const json::Value *value = event.find("bit_idx")) value->integer(&bit);
    return std::wstring(family) + L":wire:" + std::to_wstring(channel) +
           L":" + std::to_wstring(bit);
}

DeviceState deviceState(const json::Value &event, std::wstring_view family) {
    DeviceState state;
    state.key = deviceKey(event, family);
    state.manualId = fieldString(event, "manual_id");
    state.address = fieldString(event, "address");
    if (state.address.empty()) state.address = fieldString(event, "wire_label");
    if (state.address.empty()) state.address = fieldString(event, "wire");
    state.name = fieldString(event, "name");
    state.kind = fieldString(event, "kind");
    if (family != L"lamp" && !fieldString(event, "driver_kind").empty())
        state.kind = fieldString(event, "driver_kind");
    if (state.kind.empty()) state.kind = fieldString(event, "lamp_kind");
    if (state.kind.empty() && family == L"servo") state.kind = L"SERVO";
    std::int64_t integer = 0;
    if (const json::Value *value = event.find("slot");
        value && value->integer(&integer))
        state.slot = static_cast<int>(integer);
    if (const json::Value *value = event.find("index");
        value && value->integer(&integer))
        state.index = static_cast<int>(integer);
    if (family == L"servo" && event.find("position"))
        state.value = fieldNumber(event, "position");
    else if (const json::Value *value = event.find("level");
        value && value->isNumber())
        state.value = fieldNumber(event, "level");
    else if (const json::Value *value = event.find("position");
             value && value->isNumber())
        state.value = fieldNumber(event, "position");
    else
        state.value = fieldNumber(event, "value");
    state.active = fieldBoolean(event, "active") ||
                   fieldBoolean(event, "logical") ||
                   fieldBoolean(event, "closed") ||
                   (family != L"servo" && state.value != 0.0);
    state.stateKnown = !event.find("state_known") || fieldBoolean(event, "state_known");
    state.sequence = fieldUnsigned(event, "sequence");
    state.observedMs = GetTickCount64();
    const auto duration = fieldUnsigned(event, "duration_ms");
    state.durationKnown = event.find("duration_ms") && duration <= UINT32_MAX;
    if (state.durationKnown) state.durationMs = static_cast<std::uint32_t>(duration);
    state.operation = fieldString(event, "operation");
    state.powerKnown = (family == L"driver" ||
        (family == L"servo" && !event.find("position"))) && event.find("level");
    if (const auto* native = event.find("native")) {
        state.native = RuntimeNativeSignal{uint32_t(fieldUnsigned(*native, "kind")), uint32_t(fieldUnsigned(*native, "controller")),
            uint32_t(fieldUnsigned(*native, "number")), uint32_t(fieldUnsigned(*native, "flags")), 0, 0, 0, fieldUnsigned(*native, "timestamp_us")};
        state.kind = state.native->kind == 2 ? L"RGB_PACKED" : L"COIL"; state.operation = L"level";
    }
    return state;
}

void upsert(std::vector<DeviceState> *states, DeviceState state) {
    const auto existing = std::find_if(
        states->begin(), states->end(), [&](const DeviceState &candidate) {
            return candidate.key == state.key;
        });
    if (existing == states->end()) states->push_back(std::move(state));
    else *existing = std::move(state);
}

void loadArray(const json::Value &event, std::string_view key,
               std::wstring_view family, std::vector<DeviceState> *states) {
    states->clear();
    const json::Value *array = event.find(key);
    if (!array || !array->isArray()) return;
    for (const json::Value &item : array->array())
        if (item.isObject()) states->push_back(deviceState(item, family));
}

void applyEvent(const json::Value &event, Snapshot *snapshot) {
    const std::wstring kind = fieldString(event, "event");
    if (kind == L"snapshot") {
        // Resynchronization (including checkpoint restore) starts a new observation.
        ++snapshot->sessionGeneration;
        snapshot->switchHistory = {};
        snapshot->outputHistory.clear();
        snapshot->discardedOutputSequence = 0;
        if (event.find("dropped_events")) {
            snapshot->droppedDeviceEvents = fieldUnsigned(event, "dropped_events");
            snapshot->deviceHealthKnown = true;
        }
        loadArray(event, "switches", L"switch", &snapshot->switches);
        loadArray(event, "lamps", L"lamp", &snapshot->lamps);
        loadArray(event, "drivers", L"driver", &snapshot->drivers);
        loadArray(event, "servos", L"servo", &snapshot->servos);
    } else if (kind == L"switch_change") {
        auto state = deviceState(event, L"switch");
        std::uint64_t timestamp = 0;
        const auto *time = event.find("timestamp_ns");
        const auto *logical = event.find("logical");
        const bool precise = fieldBoolean(event, "precise") && state.sequence != 0 &&
            time && time->unsignedInteger(&timestamp) && logical && logical->isBoolean();
        snapshot->switchHistory.append({0, state.sequence, timestamp,
            state.manualId, state.name, state.active, precise});
        upsert(&snapshot->switches, std::move(state));
    } else if (kind == L"lamp_change" || kind == L"driver_change" ||
               kind == L"servo_change") {
        const std::wstring_view family = kind == L"lamp_change" ? L"lamp" :
            kind == L"driver_change" ? L"driver" : L"servo";
        DeviceState change = deviceState(event, family);
        // Configuration refreshes must not overwrite a real pulse or hold.
        if (kind == L"driver_change" && change.operation == L"config") return;
        if (kind == L"lamp_change") upsert(&snapshot->lamps, change);
        else if (kind == L"driver_change") upsert(&snapshot->drivers, change);
        else upsert(&snapshot->servos, change);
        snapshot->outputHistory.push_back(std::move(change));
        if (snapshot->outputHistory.size() > detail::kMaximumOutputHistory) {
            snapshot->discardedOutputSequence = snapshot->outputHistory[
                detail::kMaximumOutputHistory / 4 - 1].sequence;
            snapshot->outputHistory.erase(
                snapshot->outputHistory.begin(),
                snapshot->outputHistory.begin() +
                    static_cast<std::ptrdiff_t>(
                        detail::kMaximumOutputHistory / 4));
        }
    } else if (kind == L"display_text") {
        DisplayTextSnapshot display;
        display.sequence = fieldUnsigned(event, "sequence");
        const json::Value *items = event.find("items");
        if (items && items->isArray())
            for (const json::Value &item : items->array()) {
                const std::wstring value = fieldString(item, "text");
                if (!value.empty()) display.items.push_back(value);
            }
        if (display.sequence) {
            snapshot->displayTextHistory.push_back(std::move(display));
            if (snapshot->displayTextHistory.size() >
                detail::kMaximumDisplayTextHistory)
                snapshot->displayTextHistory.erase(
                    snapshot->displayTextHistory.begin(),
                    snapshot->displayTextHistory.begin() +
                        static_cast<std::ptrdiff_t>(
                            detail::kMaximumDisplayTextHistory / 4));
        }
    }
}

}  // namespace

bool applyServerLine(std::string_view line, Snapshot *snapshot,
                     std::wstring *error) {
    if (!snapshot) {
        if (error) *error = L"Remote snapshot destination is missing.";
        return false;
    }
    json::Value message;
    std::string parseError;
    if (!json::parse(line, &message, &parseError, detail::kMaximumLineBytes)) {
        if (error) *error = L"Invalid Kiki control frame: " + wide(parseError);
        return false;
    }
    return detail::applyServerMessage(message, snapshot, error);
}

bool detail::applyServerMessage(const json::Value &message, Snapshot *snapshot,
                                std::wstring *error) {
    if (!snapshot || !message.isObject() || !validNative(message)) {
        if (error) *error = L"Invalid Kiki control frame.";
        return false;
    }
    const std::wstring type = fieldString(message, "type");
    if (type == L"hello") {
        ++snapshot->sessionGeneration;
        if (!snapshot->sessionGeneration) ++snapshot->sessionGeneration;
        std::int64_t protocol = 0;
        const json::Value *protocolValue = message.find("proto");
        const std::wstring profile = fieldString(message, "profile");
        const std::wstring owner = fieldString(message, "owner");
        if (!protocolValue || !protocolValue->integer(&protocol) ||
            !detail::matchesSession(message) ||
            profile.empty() ||
            (owner != L"embedder" && owner != L"attachment")) {
            if (error) *error = L"Kiki control handshake was rejected.";
            return false;
        }
        snapshot->connected = true;
        // The first inventory can arrive in a later TCP read. Never attach
        // the previous game's rows to a newly validated session.
        snapshot->switches.clear();
        snapshot->lamps.clear();
        snapshot->drivers.clear();
        snapshot->servos.clear();
        snapshot->switchHistory = {};
        snapshot->outputHistory.clear();
        snapshot->discardedOutputSequence = 0;
        snapshot->droppedDeviceEvents = 0;
        snapshot->deviceHealthKnown = false;
        snapshot->displayTextHistory.clear();
        snapshot->profile = profile;
        loadCapabilities(message, snapshot);
        snapshot->ownsSwitchInput = owner == L"attachment";
        snapshot->status = L"Attached to " + profile;
    } else if (!snapshot->connected) {
        if (error)
            *error = L"Kiki control data arrived before a valid handshake.";
        return false;
    } else if (type == L"snapshot" || type == L"event") {
        const json::Value *payload = message.find("payload");
        if (payload && payload->isObject()) applyEvent(*payload, snapshot);
    } else if (type == L"input_ownership") {
        const std::wstring owner = fieldString(message, "owner");
        if (owner != L"embedder" && owner != L"attachment") {
            if (error) *error = L"Kiki control owner is invalid.";
            return false;
        }
        snapshot->ownsSwitchInput = owner == L"attachment";
        snapshot->status = snapshot->ownsSwitchInput
            ? L"Attached · switch control acquired"
            : L"Attached · following the table";
    } else if (type == L"device_health") {
        if (message.find("dropped_events")) {
            snapshot->droppedDeviceEvents = fieldUnsigned(message, "dropped_events");
            snapshot->deviceHealthKnown = true;
        }
    } else if (type == L"status") {
        snapshot->status = fieldString(message, "text");
    } else if (type == L"failed") {
        snapshot->status =
            L"Runtime failed: " + fieldString(message, "error");
        snapshot->ownsSwitchInput = false;
    } else if (type == L"bye") {
        snapshot->status =
            L"Engine closed the link: " + fieldString(message, "reason");
        snapshot->connected = false;
        snapshot->ownsSwitchInput = false;
        snapshot->capabilities.clear();
    }
    ++snapshot->sequence;
    if (error) error->clear();
    return true;
}

}  // namespace kiki::native::remote
