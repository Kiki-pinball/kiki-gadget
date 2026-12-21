#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include <optional>

namespace kiki::native {

struct DisplaySnapshot {
    uint32_t width = 0;
    uint32_t height = 0;
    uint64_t sequence = 0;
    std::vector<uint8_t> bgra;
    // Shared host presentation metadata. Index identifies an independent
    // surface; role 1=main, 2=playfield, 3=auxiliary. Pixels are normalized BGRA.
    uint32_t index = 0, role = 1;
};

struct RuntimeSwitchState {
    std::wstring manualId;
    std::wstring address;
    std::wstring name;
    bool desiredClosed = false;
    bool visibleClosed = false;
    bool stateKnown = false;
};

struct RuntimeLampState {
    std::wstring manualId;
    std::wstring name;
    std::wstring kind;
    std::uint32_t value = 0;
    bool active = false;
};

// Native mechanism units and controller clock survive every snapshot layer.
struct RuntimeNativeSignal {
    uint32_t kind = 0, controller = 0, number = 0, flags = 0;
    double speed = 0, acceleration = 0, deceleration = 0;
    uint64_t timestampUs = 0;
};

struct RuntimeDeviceState {
    std::wstring manualId;
    std::wstring address;
    std::wstring name;
    std::wstring kind;
    int slot = -1;
    int index = -1;
    double value = 0.0;
    bool active = false;
    std::optional<RuntimeNativeSignal> native;
    bool stateKnown = true;
};

struct RuntimeDeviceSnapshot {
    std::vector<RuntimeDeviceState> switches;
    std::uint64_t droppedEvents = 0;
    std::vector<RuntimeDeviceState> drivers;
    std::vector<RuntimeDeviceState> servos;
    std::vector<RuntimeDeviceState> lamps;
};

// A display-only observation. Consumers retain immutable metadata and switch
// diagnostics without entering the runtime from a paint or browser callback.
struct RuntimeObservedDeviceSnapshot {
    RuntimeDeviceSnapshot devices;
    std::vector<RuntimeSwitchState> switches;
    std::wstring profile, status, error, switchError;
    std::uint64_t sampledAt = 0, sessionId = 0;
    bool connected = false, switchesAvailable = false;
};

// Native mechanism values keep their units, controller identity and original
// event time. No UI or emulator implementation types cross this boundary.

struct RuntimeOutputChange {
    // Host observation cursor, reset with the session/checkpoint history.
    // Lamp/GI values are samples; a fade can advance without a native write.
    std::uint64_t sequence = 0;
    std::wstring kind;
    std::wstring manualId;
    std::wstring name;
    double value = 0;
    std::wstring deviceKey;
    std::wstring operation;
    std::uint64_t observedMs = 0;
    std::uint32_t durationMs = 0;
    bool active = false;
    bool powerKnown = false;
    bool durationKnown = false;
    std::optional<RuntimeNativeSignal> native;
};

struct RuntimeDisplayTextSnapshot {
    std::uint64_t sequence = 0;
    std::vector<std::wstring> items;
    bool ordered = false;
};

struct RuntimeBallDeviceCount {
    std::uint32_t index = 0;
    std::uint32_t count = 0;
    std::wstring name;
};

struct RuntimeStartDiagnostics {
    bool valid = false;
    std::uint32_t validFields = 0;
    std::uint32_t phaseMask = 0;
    std::vector<RuntimeBallDeviceCount> devices;
};

struct RuntimeScenarioHealth {
    bool conclusive = false;
    std::vector<std::wstring> losses;
};

struct RuntimeProfileProbe {
    bool conclusive = false;
    bool found = false;
    bool valid = false;
    std::uint32_t value = 0;
    std::wstring label;
};

struct RuntimeDisplayRates {
    double sourceFps = 0.0;
    double hostFps = 0.0;
    double renderFps = 0.0;
    double drawFps = 0.0;
    bool sourceAvailable = false;
    bool hostAvailable = false;
    bool renderAvailable = false;
    bool drawAvailable = false;
};

struct RuntimeGuestThread {
    std::uint32_t tid = 0;
    std::wstring name;
    std::wstring state;
    std::wstring waitReason;
    std::uint64_t programCounter = 0;
    std::uint64_t syscallCount = 0;
};

struct RuntimeGuestMemoryRegion {
    std::uint64_t base = 0;
    std::uint64_t size = 0;
    std::uint64_t presentBytes = 0;
    std::uint64_t backingOffset = 0;
    std::uint32_t protection = 0;
    std::uint32_t kind = 0;
    std::uint32_t flags = 0;
    std::wstring name;
};

struct RuntimeIcEvent {
    std::uint64_t sequence = 0;
    std::uint64_t uptimeMicroseconds = 0;
    bool outgoing = false;
    bool truncated = false;
    int httpStatus = 0;
    std::uint32_t bodyBytes = 0;
    std::wstring method;
    std::wstring url;
    std::wstring contentType;
    std::wstring body;
};

}  // namespace kiki::native
