#pragma once

#include "../../../../platform/windows/PortableEnvironment.h"

#include "../SwitchHistory.h"
#include "../../host/RuntimeHostTypes.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace kiki::native::remote {

struct DeviceState {
    std::wstring key;
    std::wstring manualId;
    std::wstring address;
    std::wstring name;
    std::wstring kind;
    int slot = -1;
    int index = -1;
    double value = 0.0;
    bool active = false;
    std::uint64_t sequence = 0;
    std::uint64_t observedMs = 0;
    std::uint32_t durationMs = 0;
    std::wstring operation;
    bool powerKnown = false;
    bool durationKnown = false;
    bool stateKnown = true; // Older peers report observed switch levels.
    std::optional<RuntimeNativeSignal> native;
};

struct DisplayTextSnapshot {
    std::uint64_t sequence = 0;
    std::vector<std::wstring> items;
};

struct Snapshot {
    bool connected = false;
    bool ownsSwitchInput = false;
    std::wstring profile;
    std::wstring status = L"Not attached";
    std::set<std::wstring> capabilities;
    std::vector<DeviceState> switches;
    std::vector<DeviceState> lamps;
    std::vector<DeviceState> drivers;
    std::vector<DeviceState> servos;
    switch_history::Buffer switchHistory;
    std::vector<DeviceState> outputHistory;
    std::vector<DisplayTextSnapshot> displayTextHistory;
    std::uint64_t sequence = 0;
    std::uint64_t sessionGeneration = 0;
    std::uint64_t discardedOutputSequence = 0;
    std::uint64_t droppedDeviceEvents = 0;
    bool deviceHealthKnown = false;

    bool supports(std::wstring_view capability) const {
        return capabilities.count(std::wstring(capability)) != 0;
    }
};

bool applyServerLine(std::string_view line, Snapshot *snapshot,
                     std::wstring *error = nullptr);
std::string ownershipCommand(bool acquire);
std::string switchCommand(std::wstring_view manualId,
                          std::string_view action, int holdMilliseconds = 120);
std::string runtimeRequestCommand(std::uint64_t requestId,
                                  std::string_view operation,
                                  std::string_view parametersJson = "{}");

class Session {
public:
    Session() = default;
    ~Session();
    Session(const Session &) = delete;
    Session &operator=(const Session &) = delete;

    /* Answers whether the session should keep trying to reach VPX before
     * the first handshake. A managed launch passes a check that stays true
     * while the launched VPX process is open, so a table that loads slowly
     * is still attached once its script starts. Without one, the session
     * tries four times about a second apart and then gives up, which suits
     * a manual attach to a VPX the user believes is already running. */
    using FirstAnswerWait = std::function<bool()>;

    bool start(SessionLog *log, std::wstring *error = nullptr,
               std::uint16_t port = 47800,
               FirstAnswerWait keepWaitingForFirstAnswer = {});
    void stop();
    bool running() const { return running_.load(); }
    // Connection metadata only; does not copy device rows or causal histories.
    Snapshot connectionState() const;
    Snapshot snapshot() const;
    switch_history::Batch switchHistoryAfter(std::uint64_t after) const;
    std::uint64_t outputChangeCursor() const;
    std::vector<DeviceState> outputChangesAfter(std::uint64_t sequence) const;
    bool readOutputChangesAfter(std::uint64_t sequence,
        std::vector<DeviceState> *changes, std::wstring *error) const;
    std::uint64_t displayTextCursor() const;
    std::vector<DisplayTextSnapshot> displayTextAfter(
        std::uint64_t sequence) const;
    bool requestSwitchInput(bool acquire, std::wstring *error = nullptr);
    bool sendSwitch(std::wstring_view manualId, std::string_view action,
                    int holdMilliseconds, std::wstring *error = nullptr);
    bool runtimeRequest(std::string_view operation,
                        std::string_view parametersJson,
                        std::string *resultJson,
                        std::wstring *error = nullptr);

private:
    friend struct RemoteSessionTestAccess;
    void run(std::uint16_t port, FirstAnswerWait keepWaitingForFirstAnswer);
    bool sendLine(const std::string &line, std::wstring *error);
    bool handleRuntimeResponse(std::string_view line);
    void setStatus(const std::wstring &status, bool connected = false);

    SessionLog *log_ = nullptr;
    mutable std::mutex snapshotMutex_;
    Snapshot snapshot_;
    std::mutex sendMutex_;
    std::thread thread_;
    std::atomic<bool> running_{false};
    std::atomic<std::uintptr_t> socket_{static_cast<std::uintptr_t>(~0ULL)};
    struct PendingResponse {
        bool ready = false;
        bool ok = false;
        std::string result;
        std::wstring error;
    };
    std::mutex responseMutex_;
    std::condition_variable responseReady_;
    std::map<std::uint64_t, PendingResponse> responses_;
    std::atomic<std::uint64_t> nextRequestId_{1};
};

}  // namespace kiki::native::remote
