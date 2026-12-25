#pragma once

#include "RuntimeHostTypes.h"
#include "SystemAudioQueue.h"
#include <future>
#include "../sessions/SwitchHistory.h"
#include <windows.h>
#include <atomic>
#include <array>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <tuple>

namespace kiki::native {
// Resolved by package management, not by a display/tool window. Addresses and
// labels belong to the system package; hosts do not translate Stern numbers.
struct SystemInput {
    uint32_t number = 0;
    std::wstring name;
    // Raw contact level for standalone Run ROM only. Absent preserves the
    // module default. This is independent of electrical NC/NO polarity.
    std::optional<bool> standaloneClosed;
    std::wstring displayName;
};
// Optional package-described Run ROM fixture. This supplies test position
// feedback; it is not a playfield or a claim about physical mechanism geometry.
struct SystemStandaloneAxis {
    uint32_t controller = 0, number = 0;
    double initialPosition = 0, homePosition = 0, sensorEpsilon = .001;
};
// Evidence a host's launch preparation hands to its own session start, such as
// files it already verified and still holds. Sessions ignore what they do not know.
struct LaunchProof {
    virtual ~LaunchProof() = default;
};
struct SystemLaunch {
    std::wstring module, profile, engineDirectory;
    std::string system, game, state, run, python, manifest;
    unsigned capabilities = 0;
    std::vector<SystemInput> inputs;
    std::vector<SystemStandaloneAxis> standaloneAxes;
    std::map<std::tuple<uint32_t, uint32_t, uint32_t>, std::wstring> outputNames;
    // Optional roles by module display index. The ABI supplies the actual frame geometry.
    std::vector<uint32_t> displayRoles;
    std::shared_ptr<const LaunchProof> proof;
    // Optional: true once the caller gave up on this start. A session start
    // polls it while it waits and then stops and releases what it opened.
    std::function<bool()> cancelled;
    // Monotonic Windows ticks. Zero disables per-launch diagnostics.
    uint64_t requestedAt = 0, windowPaintedAt = 0;
};

// One consumer of the module queues, shared by the normal ROM renderer and
// AdvancedSession tools. All calls into the C ABI are serialized here.
class SystemSession {
public:
    virtual ~SystemSession() = default;
    virtual bool start(const SystemLaunch &, uint64_t generation, std::wstring *error, uint32_t *childExit = nullptr) = 0;
    virtual void stop() = 0;
    virtual bool running() const = 0;
    virtual std::wstring stateText(bool *failed = nullptr) const = 0;
    virtual std::wstring diagnostics() const = 0;
    virtual void presented(uint64_t) {}
    virtual std::wstring shutdownReport() const = 0;
    virtual std::shared_ptr<const DisplaySnapshot> display() const = 0;
    virtual std::shared_ptr<const DisplaySnapshot> secondaryDisplay() const = 0;
    virtual std::vector<std::shared_ptr<const DisplaySnapshot>> displays() const = 0;
    virtual bool displayCounters(uint64_t *published, uint64_t *read) const = 0;
    virtual std::shared_ptr<const RuntimeObservedDeviceSnapshot> observation() const = 0;
    virtual bool setSwitch(const std::wstring &, bool, std::wstring *) = 0;
    virtual bool motionFeedback(uint32_t axis, double position, bool sensor, std::wstring *) = 0;
    virtual switch_history::Batch switchHistory(uint64_t after) const = 0;
    virtual uint64_t outputCursor() const = 0;
    virtual bool outputs(uint64_t after, std::vector<RuntimeOutputChange> *, std::wstring *) const = 0;
    virtual uint32_t sampleRate() const = 0;
    virtual uint32_t channels() const = 0;
    virtual size_t readAudio(int16_t *, size_t) = 0;
};

}
