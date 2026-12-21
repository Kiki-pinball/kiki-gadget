#pragma once

#include "../../../../platform/windows/PortableEnvironment.h"

#include "RemoteDiagnostics.h"
#include "../SwitchHistory.h"
#include "../../host/RuntimeHostTypes.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace kiki::native::json { class Value; }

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

    // The application log outlives this session, including final worker teardown.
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
                        std::wstring *error = nullptr,
                        std::uint64_t expectedGeneration = 0);
    DiagnosticIdentity diagnosticIdentity(DiagnosticView view) const;
    // A poll only collects or queues work. The caller owns the displayed rows.
    DiagnosticPoll pollDiagnostic(DiagnosticView view, std::uint64_t generation,
                                  std::uint64_t after = 0, bool force = false);
    void invalidateDiagnostic(DiagnosticView view);

private:
    friend struct RemoteSessionTestAccess;
    struct Connection {
        std::uint64_t epoch;
        std::uint16_t port;
        FirstAnswerWait keepWaiting;
        SessionLog *log;
    };
    void worker();
    void run(const Connection &connection);
    bool current(const Connection &connection) const {
        return epoch_.load() == connection.epoch;
    }
    void setStatus(const Connection &connection, const std::wstring &status);
    bool acceptLine(const Connection &connection, std::string_view line);
    DiagnosticIdentity diagnosticIdentityLocked(DiagnosticView view) const;
    bool serviceDiagnostics(const Connection &connection);
    void handleRuntimeResponse(const json::Value &message);
    void cancelPendingLocked(const wchar_t *reason);
    void retireLocked(const wchar_t *reason);
    // A single nonblocking attempt. Tests exercise the same framing and
    // cancellation paths with an in-memory stream.
    static int sendBytes(std::uintptr_t socket, std::string_view bytes);
    decltype(&sendBytes) writeBytes_ = &sendBytes;
    detail::WriteResult tryWriteLocked(const std::string &line);
    bool sendLocked(const std::string &line, std::wstring *error);

    // Serializes publication, nonblocking writes, the observed generation,
    // input ownership and retirement. Only the connection thread closes a
    // socket. No select, reply wait, logging or join holds this mutex.
    mutable std::mutex snapshotMutex_;
    Snapshot snapshot_;
    static constexpr std::uintptr_t noSocket = ~std::uintptr_t{0};
    std::uintptr_t socket_ = noSocket;
    std::thread thread_;
    std::atomic<bool> running_{false};
    std::atomic<std::uint64_t> epoch_{0};
    std::optional<Connection> pendingConnection_;
    std::condition_variable workerReady_;
    bool closing_ = false;

    struct PendingResponse {
        bool ready = false;
        bool ok = false;
        std::string result;
        std::wstring error;
    };
    std::condition_variable responseReady_;
    std::map<std::uint64_t, PendingResponse> responses_;
    std::uint64_t nextRequestId_ = 1;
    detail::Diagnostics diagnostics_;
};

}  // namespace kiki::native::remote
