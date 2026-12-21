#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "RemoteSession.h"

#include <winsock2.h>

namespace kiki::native::remote {
namespace {
Snapshot connectionMetadata(const Snapshot &source) {
    Snapshot result;
    result.connected = source.connected;
    result.ownsSwitchInput = source.ownsSwitchInput;
    result.profile = source.profile;
    result.status = source.status;
    result.capabilities = source.capabilities;
    result.sequence = source.sequence;
    result.sessionGeneration = source.sessionGeneration;
    result.discardedOutputSequence = source.discardedOutputSequence;
    result.droppedDeviceEvents = source.droppedDeviceEvents;
    result.deviceHealthKnown = source.deviceHealthKnown;
    return result;
}
}

Session::~Session() { stop(); }

bool Session::start(SessionLog *log, std::wstring *error,
                    std::uint16_t port,
                    FirstAnswerWait keepWaitingForFirstAnswer) {
    if (running_.exchange(true)) return true;
    log_ = log;
    {
        std::lock_guard lock(snapshotMutex_);
        const auto generation = snapshot_.sessionGeneration + 1;
        snapshot_ = {};
        snapshot_.sessionGeneration = generation ? generation : 1;
        snapshot_.status = L"Connecting to VPX at 127.0.0.1:" +
                           std::to_wstring(port) + L"…";
    }
    try {
        thread_ = std::thread(
            [this, port, wait = std::move(keepWaitingForFirstAnswer)] {
                run(port, wait);
            });
    } catch (...) {
        running_ = false;
        if (error) *error = L"Could not start the VPX attachment thread.";
        return false;
    }
    if (error) error->clear();
    return true;
}

void Session::stop() {
    if (!running_.exchange(false)) {
        if (thread_.joinable()) thread_.join();
        return;
    }
    const SOCKET socket = static_cast<SOCKET>(socket_.exchange(
        static_cast<std::uintptr_t>(INVALID_SOCKET)));
    if (socket != INVALID_SOCKET) {
        shutdown(socket, SD_BOTH);
        closesocket(socket);
    }
    if (thread_.joinable()) thread_.join();
    {
        std::lock_guard responseLock(responseMutex_);
        for (auto &[id, response] : responses_) {
            (void)id;
            response.ready = true;
            response.ok = false;
            response.error = L"The VPX control link closed.";
        }
    }
    responseReady_.notify_all();
    std::lock_guard lock(snapshotMutex_);
    snapshot_.connected = false;
    snapshot_.ownsSwitchInput = false;
    snapshot_.capabilities.clear();
    snapshot_.status = L"Not attached";
    ++snapshot_.sequence;
}

Snapshot Session::connectionState() const {
    std::lock_guard lock(snapshotMutex_);
    return connectionMetadata(snapshot_);
}

Snapshot Session::snapshot() const {
    std::lock_guard lock(snapshotMutex_);
    Snapshot result = connectionMetadata(snapshot_);
    result.switches = snapshot_.switches;
    result.lamps = snapshot_.lamps;
    result.drivers = snapshot_.drivers;
    result.servos = snapshot_.servos;
    return result;
}

switch_history::Batch Session::switchHistoryAfter(std::uint64_t after) const {
    std::lock_guard lock(snapshotMutex_);
    auto result = snapshot_.switchHistory.read(after);
    result.available = snapshot_.connected;
    result.precise = snapshot_.supports(L"switch_history") && snapshot_.deviceHealthKnown;
    result.generation = snapshot_.sessionGeneration;
    result.profile = snapshot_.profile;
    result.dropped = snapshot_.droppedDeviceEvents;
    return result;
}

std::uint64_t Session::outputChangeCursor() const {
    std::lock_guard lock(snapshotMutex_);
    return snapshot_.outputHistory.empty()
        ? 0
        : snapshot_.outputHistory.back().sequence;
}

std::vector<DeviceState> Session::outputChangesAfter(
    std::uint64_t sequence) const {
    std::lock_guard lock(snapshotMutex_);
    std::vector<DeviceState> result;
    for (const DeviceState &change : snapshot_.outputHistory)
        if (change.sequence > sequence) result.push_back(change);
    return result;
}

bool Session::readOutputChangesAfter(std::uint64_t sequence,
    std::vector<DeviceState> *changes, std::wstring *error) const {
    if (!changes) return false;
    std::lock_guard lock(snapshotMutex_);
    changes->clear();
    if (!snapshot_.connected || sequence < snapshot_.discardedOutputSequence ||
        sequence > (snapshot_.outputHistory.empty() ? 0 : snapshot_.outputHistory.back().sequence)) {
        if (error) *error = L"Device history is disconnected, overwritten or rewound.";
        return false;
    }
    for (const auto &change : snapshot_.outputHistory)
        if (change.sequence > sequence) changes->push_back(change);
    if (error) error->clear();
    return true;
}

std::uint64_t Session::displayTextCursor() const {
    std::lock_guard lock(snapshotMutex_);
    return snapshot_.displayTextHistory.empty()
        ? 0
        : snapshot_.displayTextHistory.back().sequence;
}

std::vector<DisplayTextSnapshot> Session::displayTextAfter(
    std::uint64_t sequence) const {
    std::lock_guard lock(snapshotMutex_);
    std::vector<DisplayTextSnapshot> result;
    for (const DisplayTextSnapshot &snapshot : snapshot_.displayTextHistory)
        if (snapshot.sequence > sequence) result.push_back(snapshot);
    return result;
}

void Session::setStatus(const std::wstring &status, bool connected) {
    std::lock_guard lock(snapshotMutex_);
    snapshot_.status = status;
    snapshot_.connected = connected;
    if (!connected) snapshot_.ownsSwitchInput = false;
    ++snapshot_.sequence;
    if (log_) log_->write(L"[remote] " + status);
}

}  // namespace kiki::native::remote
