#include "AdvancedSession.h"
#include "DeviceSnapshot.h"
#include <algorithm>

namespace kiki::native::advanced_session {

namespace {

OutputChange outputChange(const RuntimeOutputChange &change) {
    return {change.sequence, change.kind, change.manualId, change.name,
        change.value, change.deviceKey, change.operation, change.observedMs,
        change.durationMs, change.active, change.powerKnown, change.durationKnown, change.native};
}

OutputChange outputChange(const remote::DeviceState &change) {
    const bool mechanism = change.key.rfind(L"driver:", 0) == 0 ||
        change.key.rfind(L"servo:", 0) == 0;
    return {change.sequence, mechanism ? L"COIL" : change.kind, change.manualId,
        change.name, static_cast<double>(change.value), change.key,
        change.operation, change.observedMs, change.durationMs, change.active,
        change.powerKnown, change.durationKnown, change.native};
}

}  // namespace

switch_history::Batch Session::switchHistoryAfter(std::uint64_t after) const {
    if (auto *local = localRuntime()) return local->switchHistoryAfter(after);
    if (auto *attached = attachedVpx()) return attached->switchHistoryAfter(after);
    return {};
}

remote::Snapshot Session::deviceSnapshot() const {
    if (RuntimeHost *local = localRuntime()) {
        RuntimeDeviceSnapshot devices;
        std::wstring error;
        if (!local->deviceStates(&devices, &error)) {
            remote::Snapshot result;
            result.status = error;
            return result;
        }
        auto result = deviceSnapshotFromLocal(devices);
        result.profile = local->profileId();
        result.sessionGeneration = local->sessionId();
        return result;
    }
    if (auto *attached = attachedVpx()) return attached->snapshot();
    return {};
}

remote::Snapshot Session::observedDeviceSnapshot() const {
    if (RuntimeHost *local = localRuntime()) {
        const auto observed = local->observedDeviceStates();
        if (!observed) {
            remote::Snapshot result;
            result.status = L"Loading device observations...";
            return result;
        }
        auto result = observed->connected
            ? deviceSnapshotFromLocal(observed->devices) : remote::Snapshot{};
        result.profile = observed->profile;
        result.sessionGeneration = observed->sessionId;
        result.status = observed->error.empty() ? observed->status : observed->error;
        return result;
    }
    if (auto *attached = attachedVpx()) return attached->snapshot();
    return {};
}

std::uint64_t Session::outputChangeCursor() const {
    if (RuntimeHost *local = localRuntime()) {
        local->serviceOutputChanges();
        return local->outputChangeCursor();
    }
    remote::Session *attached = attachedVpx();
    return attached ? attached->outputChangeCursor() : 0;
}

std::vector<OutputChange> Session::outputChangesAfter(
    std::uint64_t sequence) const {
    std::vector<OutputChange> result;
    if (RuntimeHost *local = localRuntime()) {
        for (const RuntimeOutputChange &change :
             local->outputChangesAfter(sequence))
            result.push_back(outputChange(change));
        return result;
    }
    remote::Session *attached = attachedVpx();
    if (!attached) return result;
    for (const remote::DeviceState &change :
         attached->outputChangesAfter(sequence))
        result.push_back(outputChange(change));
    return result;
}

bool Session::readOutputChangesAfter(std::uint64_t sequence,
    std::vector<OutputChange> *changes, std::wstring *error) const {
    if (!changes) return false;
    changes->clear();
    if (RuntimeHost *local = localRuntime()) {
        std::vector<RuntimeOutputChange> observed;
        if (!local->readOutputChangesAfter(sequence, &observed, error)) return false;
        for (const auto &change : observed)
            changes->push_back(outputChange(change));
        return true;
    }
    remote::Session *attached = attachedVpx();
    std::vector<remote::DeviceState> observed;
    if (!attached || !attached->readOutputChangesAfter(sequence, &observed, error)) return false;
    for (const auto &change : observed)
        changes->push_back(outputChange(change));
    return true;
}

bool Session::currentOutputValue(const std::wstring &kind,
                                 const std::wstring &manualIdOrName,
                                 double *value,
                                 std::wstring *error) const {
    if (!value) return false;
    const std::vector<OutputQuery> queries = {{kind, manualIdOrName}};
    std::vector<double> values;
    if (!currentOutputValues(queries, &values, error) || values.size() != 1u)
        return false;
    *value = values.front();
    return true;
}

bool Session::currentOutputValues(const std::vector<OutputQuery> &queries,
                                  std::vector<double> *values,
                                  std::wstring *error) const {
    if (!values || queries.empty()) return false;
    values->clear();
    auto same = [](const std::wstring &left, const std::wstring &right) {
        return _wcsicmp(left.c_str(), right.c_str()) == 0;
    };
    auto findValue = [&](const auto &drivers, const auto &servos,
                         const auto &lamps, const OutputQuery &query,
                         double *value) {
        auto matchesIdentity = [&](const auto &candidate) {
            return same(candidate.manualId, query.manualIdOrName) ||
                   same(candidate.name, query.manualIdOrName);
        };
        auto matchesFamily = [&](const std::wstring &candidateKind,
                                 bool lampFamily) {
            if (same(query.kind, L"COIL")) return !lampFamily;
            if (same(query.kind, L"GI"))
                return lampFamily && same(candidateKind, L"GI");
            return same(query.kind, L"LAMP") && lampFamily &&
                   !same(candidateKind, L"GI");
        };
        for (const auto &candidate : drivers)
            if (matchesFamily(candidate.kind, false) &&
                matchesIdentity(candidate)) {
                *value = candidate.value;
                return true;
            }
        if (same(query.kind, L"COIL"))
            for (const auto &candidate : servos)
                if (matchesIdentity(candidate)) {
                    *value = candidate.value;
                    return true;
                }
        for (const auto &candidate : lamps)
            if (matchesFamily(candidate.kind, true) &&
                matchesIdentity(candidate)) {
                *value = candidate.value;
                return true;
            }
        return false;
    };
    if (RuntimeHost *local = localRuntime()) {
        RuntimeDeviceSnapshot snapshot;
        if (!local->deviceStates(&snapshot, error)) return false;
        std::vector<RuntimeLampState> lamps;
        const bool needsLamps = std::any_of(queries.begin(), queries.end(),
            [&](const OutputQuery &query) {
                return same(query.kind, L"LAMP") || same(query.kind, L"GI");
            });
        if (needsLamps && !local->lampStates(&lamps, error)) return false;
        for (const OutputQuery &query : queries) {
            double value = 0;
            if (!findValue(snapshot.drivers, snapshot.servos, lamps,
                           query, &value))
                break;
            values->push_back(value);
        }
    } else if (remote::Session *attached = attachedVpx()) {
        const remote::Snapshot snapshot = attached->snapshot();
        for (const OutputQuery &query : queries) {
            double value = 0;
            if (!findValue(snapshot.drivers, snapshot.servos, snapshot.lamps,
                           query, &value))
                break;
            values->push_back(value);
        }
    }
    if (values->size() == queries.size()) return true;
    values->clear();
    if (error)
        *error = L"One of the requested outputs is not present in the active machine profile.";
    return false;
}

std::uint64_t Session::displayTextCursor() const {
    if (RuntimeHost *local = localRuntime()) return local->displayTextCursor();
    remote::Session *attached = attachedVpx();
    return attached ? attached->displayTextCursor() : 0;
}

std::vector<DisplayTextSnapshot> Session::displayTextAfter(
    std::uint64_t sequence) const {
    std::vector<DisplayTextSnapshot> result;
    if (RuntimeHost *local = localRuntime()) {
        for (const RuntimeDisplayTextSnapshot &snapshot :
             local->displayTextAfter(sequence))
            result.push_back({snapshot.sequence, snapshot.items, snapshot.ordered});
        return result;
    }
    remote::Session *attached = attachedVpx();
    if (!attached) return result;
    for (const remote::DisplayTextSnapshot &snapshot :
         attached->displayTextAfter(sequence))
        result.push_back({snapshot.sequence, snapshot.items});
    return result;
}

}  // namespace kiki::native::advanced_session
