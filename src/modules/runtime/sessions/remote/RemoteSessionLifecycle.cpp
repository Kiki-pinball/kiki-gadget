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

Session::~Session() {
    stop();
    {
        std::lock_guard lock(snapshotMutex_);
        closing_ = true;
    }
    workerReady_.notify_all();
    if (thread_.joinable()) thread_.join();
}

bool Session::start(SessionLog *log, std::wstring *error,
                    std::uint16_t port,
                    FirstAnswerWait keepWaitingForFirstAnswer) {
    std::lock_guard lock(snapshotMutex_);
    if (running_) {
        if (error) error->clear();
        return true;
    }
    if (closing_) {
        if (error) *error = L"The VPX session is shutting down.";
        return false;
    }
    const auto generation = snapshot_.sessionGeneration + 1;
    snapshot_ = {};
    snapshot_.sessionGeneration = generation ? generation : 1;
    snapshot_.status = L"Connecting to VPX at 127.0.0.1:" + std::to_wstring(port) + L"...";
    pendingConnection_ = Connection{++epoch_, port, std::move(keepWaitingForFirstAnswer), log};
    running_ = true;
    try {
        if (!thread_.joinable()) thread_ = std::thread([this] { worker(); });
    } catch (...) {
        pendingConnection_.reset();
        running_ = false;
        snapshot_.status = L"Could not start the VPX attachment thread.";
        if (error) *error = snapshot_.status;
        return false;
    }
    workerReady_.notify_all();
    if (error) error->clear();
    return true;
}

void Session::cancelPendingLocked(const wchar_t *reason) {
    diagnostics_.clear();
    for (auto &entry : responses_) {
        auto &response = entry.second;
        if (response.ready) continue;
        response.ready = true;
        response.ok = false;
        response.error = reason;
    }
    responseReady_.notify_all();
}

void Session::retireLocked(const wchar_t *reason) {
    socket_ = noSocket;
    snapshot_.connected = false;
    snapshot_.ownsSwitchInput = false;
    snapshot_.capabilities.clear();
    snapshot_.status = reason;
    ++snapshot_.sequence;
    cancelPendingLocked(reason);
}

void Session::stop() {
    {
        std::lock_guard lock(snapshotMutex_);
        ++epoch_;
        running_ = false;
        pendingConnection_.reset();
        retireLocked(L"The VPX control link closed.");
        snapshot_.status = L"Not attached";
    }
    // Wake both the idle worker and a retry delay. The old run can no longer
    // publish, send or accept a reply, even if start() follows immediately.
    workerReady_.notify_all();
}

void Session::worker() {
    std::unique_lock lock(snapshotMutex_);
    for (;;) {
        workerReady_.wait(lock, [this] { return closing_ || pendingConnection_.has_value(); });
        if (closing_) return;
        auto connection = std::move(*pendingConnection_);
        pendingConnection_.reset();
        lock.unlock();
        run(connection);
        lock.lock();
        if (current(connection)) running_ = false;
    }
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

void Session::setStatus(const Connection &connection, const std::wstring &status) {
    {
        std::lock_guard lock(snapshotMutex_);
        if (!current(connection)) return;
        snapshot_.status = status;
        ++snapshot_.sequence;
    }
    if (connection.log) connection.log->write(L"[remote] " + status);
}

}  // namespace kiki::native::remote
