#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "WorkspaceBrowserDiagnostics.h"
#include "WorkspaceWindowIds.h"
#include "modules/launchpad/controls/QuickSwitch.h"
#include <algorithm>
#include "modules/runtime/sessions/advanced/DeviceSnapshot.h"
#include "modules/workspace/tooling/LayoutViewActions.h"
#include "platform/windows/InputMonitor.h"

namespace kiki::native::workspace {
namespace {
std::wstring sessionKey(DiagnosticsHost *owner) {
    if (!owner->advancedSession) return {};
    const auto state = owner->advancedSession->identity();
    return std::to_wstring(static_cast<int>(state.mode)) + L":" +
        std::to_wstring(state.generation) + L":" + state.profile;
}
std::uint64_t observedCursor(DiagnosticsHost *owner) {
    if (!owner->advancedSession) return 0;
    if (auto *local = owner->advancedSession->localRuntime()) return local->outputChangeCursor();
    if (auto *remote = owner->advancedSession->attachedVpx()) return remote->outputChangeCursor();
    return 0;
}
}

void BrowserDiagnostics::release(DiagnosticsHost *owner, bool abandon) {
    const auto held = frame_.held;
    auto pulses = std::move(pulses_);
    frame_.held.clear();
    pulses_.clear();
    // A terminated/replaced session no longer owns these requests. Never send
    // its release to the same numbered switch in a new game.
    if (!abandon && owner && owner->advancedSession && sessionKey(owner) == session_) {
        for (const auto &id : held) owner->advancedSession->setSwitch(id, false, nullptr);
        for (const auto &[id, deadline] : pulses) {
            (void)deadline;
            if (!held.count(id)) owner->advancedSession->setSwitch(id, false, nullptr);
        }
    }
    ++revision_;
}

void BrowserDiagnostics::view(DiagnosticsHost *owner, const std::string &mode, const std::string &game) {
    if (frame_.view == mode && frame_.gameId == game) return;
    release(owner);
    if (frame_.gameId != game)
        bindings_.clear();
    frame_.view = mode;
    frame_.gameId = game;
    actionStatus_.clear();
}

bool BrowserDiagnostics::matchesSource() const {
    const auto slash = frame_.devices.profile.find(L'/');
    const auto model = frame_.devices.profile.substr(0, slash);
    return !frame_.gameId.empty() && !model.empty() &&
        _wcsicmp(model.c_str(), wide(frame_.gameId).c_str()) == 0;
}

void BrowserDiagnostics::synchronize(DiagnosticsHost *owner) {
    frame_.historyVisible = owner->switchHistory.visible();
    const auto next = sessionKey(owner);
    if (next != session_ || scope_ != owner->scope) {
        if (scope_ != owner->scope) bindings_.clear();
        release(owner, next != session_);
        session_ = next;
        scope_ = owner->scope;
        activityStarted_ = false;
        frame_.activity.reset(0);
        actionStatus_.clear();
    }
    frame_.devices = {};
    frame_.switches.clear();
    frame_.remote = false;
    switchesAvailable_ = false;
    if (owner->advancedSession) {
        if (auto *local = owner->advancedSession->localRuntime()) {
            const auto sample = local->observedDeviceStates();
            frame_.devices.status = L"Loading runtime device inventory...";
            if (sample && sample->sessionId == local->sessionId() &&
                GetTickCount64() - sample->sampledAt <= 1000) {
                frame_.devices = advanced_session::deviceSnapshotFromLocal(sample->devices);
                frame_.devices.connected = sample->connected;
                frame_.devices.profile = sample->profile;
                frame_.devices.status = sample->error.empty() ? sample->status : sample->error;
                frame_.devices.sessionGeneration = sample->sessionId;
                frame_.switches = sample->switches;
                switchesAvailable_ = sample->switchesAvailable;
                if (!switchesAvailable_ && !sample->switchError.empty()) actionStatus_ = sample->switchError;
            }
        } else if (auto *remote = owner->advancedSession->attachedVpx()) {
            frame_.remote = true;
            frame_.devices = remote->snapshot();
            switchesAvailable_ = frame_.devices.connected;
            for (const auto &row : frame_.devices.switches) {
                const auto id = row.manualId.empty() ? row.key : row.manualId;
                if (id.empty() || hiddenBoardJumper(id)) continue;
                RuntimeSwitchState state;
                state.manualId = id;
                state.address = row.address;
                state.name = row.name.empty() ? row.key : row.name;
                state.visibleClosed = row.active;
                state.stateKnown = row.stateKnown;
                frame_.switches.push_back(std::move(state));
            }
        }
    }
    // The generation can change while acquiring a shared sample. Defer until
    // the next tick rather than attaching an old sample to a new input token.
    if (sessionKey(owner) != session_) {
        release(owner, true);
        frame_.devices.connected = false;
        frame_.switches.clear();
    }
    if (frame_.devices.connected && !activityStarted_) resetActivity(owner);
}

void BrowserDiagnostics::resetActivity(DiagnosticsHost *owner) {
    frame_.activity.reset(observedCursor(owner));
    for (const auto *rows : {&frame_.devices.drivers, &frame_.devices.servos})
        for (const auto &row : *rows) frame_.activity.baseline(row.key, row.active);
    dropBaseline_ = frame_.devices.droppedDeviceEvents;
    activityStarted_ = frame_.devices.connected;
}

void BrowserDiagnostics::service(DiagnosticsHost *owner, bool visible) {
    if (!visible) {
        if (visible_ || !frame_.held.empty() || !pulses_.empty()) release(owner);
        visible_ = false;
        return;
    }
    visible_ = true;
    const auto now = GetTickCount64();
    for (auto at = pulses_.begin(); at != pulses_.end();) {
        if (at->second > now) { ++at; continue; }
        if (owner->advancedSession && sessionKey(owner) == session_)
            owner->advancedSession->setSwitch(at->first, false, nullptr);
        at = pulses_.erase(at);
    }
    if (frame_.devices.connected && owner->advancedSession) {
        std::vector<advanced_session::OutputChange> changes;
        if (owner->advancedSession->readOutputChangesAfter(frame_.activity.cursor(), &changes, nullptr)) {
            for (const auto &change : changes)
                frame_.activity.observe({change.sequence, change.deviceKey, change.active,
                    change.observedMs, change.durationMs, change.value, change.powerKnown,
                    change.operation, change.durationKnown,
                    change.native ? std::optional<std::uint64_t>(change.native->timestampUs) : std::nullopt});
        } else frame_.activity.loseHistory(observedCursor(owner));
        if (frame_.devices.deviceHealthKnown && frame_.devices.droppedDeviceEvents != dropBaseline_)
            frame_.activity.loseHistory(frame_.activity.cursor());
    }
}

bool BrowserDiagnostics::send(DiagnosticsHost *owner, const std::wstring &id, const std::string &operation) {
    const auto found = std::find_if(frame_.switches.begin(), frame_.switches.end(),
        [&](const auto &row) { return _wcsicmp(row.manualId.c_str(), id.c_str()) == 0; });
    if (found == frame_.switches.end() || !owner->advancedSession) {
        actionStatus_ = L"That switch is not available in the current session.";
        return false;
    }
    const auto &manual = found->manualId;
    std::wstring error;
    bool accepted = false;
    if (operation == "tap" && frame_.remote) {
        auto *remote = owner->advancedSession->attachedVpx();
        accepted = remote && remote->sendSwitch(manual, "tap", kSwitchPulseMilliseconds, &error);
    } else accepted = owner->advancedSession->setSwitch(manual, operation != "release", &error);
    if (!accepted) { actionStatus_ = error.empty() ? L"The switch request was rejected." : error; return false; }
    actionStatus_ = L"Switch " + manual + (operation == "hold" ? L" requested held." :
        operation == "release" ? L" released." : L" tapped.");
    if (operation == "hold") { frame_.held.insert(manual); pulses_.erase(manual); }
    else {
        frame_.held.erase(manual);
        if (operation == "tap" && !frame_.remote) pulses_[manual] = GetTickCount64() + kSwitchPulseMilliseconds;
        else pulses_.erase(manual);
    }
    return true;
}

bool BrowserDiagnostics::action(DiagnosticsHost *owner, HWND window, const std::string &command) {
    const auto parts = layout_editor::viewActionParts(command);
    if (parts.empty() || (parts[0] != "view" && parts[0] != "switch" && parts[0] != "inventory")) return false;
    if (!layout_editor::validDiagnosticsAction(command)) return true;
    synchronize(owner);
    if (parts[0] == "view") { view(owner, parts[1], parts[2]); return true; }
    if (parts[1] != token()) { actionStatus_ = L"The game or session changed. Try the action again."; return true; }
    struct RetireBindingToken {
        std::uint64_t &revision;
        bool binding;
        ~RetireBindingToken() { if (binding) ++revision; }
    } retire{revision_, parts[0] == "switch" && parts[2] == "bind"};
    if (parts[0] == "inventory") {
        if (frame_.view == "devices" && frame_.devices.connected && matchesSource()) resetActivity(owner);
        return true;
    }
    if (parts[2] == "history") {
        if (frame_.view == "matrix")
            owner->switchHistory.toggle(owner->tableDirectory, owner->playfieldSettings.profileId);
        return true;
    }
    if (parts[2] == "release-all") { release(owner); actionStatus_ = L"Requested switches released."; return true; }
    if (frame_.view != "matrix" || !frame_.devices.connected || !matchesSource()) {
        actionStatus_ = L"Choose the active session's game before sending switches."; return true;
    }
    if (parts[2] == "ownership") {
        std::wstring error;
        auto *remote = owner->advancedSession->attachedVpx();
        if (parts[3] == "0") release(owner);
        if (!remote || !remote->requestSwitchInput(parts[3] == "1", &error))
            actionStatus_ = error.empty() ? L"Switch ownership is unavailable." : error;
        else actionStatus_ = parts[3] == "1" ? L"Switch control requested." : L"Following table input.";
        return true;
    }
    if (!switchesAvailable_ || (frame_.remote && !frame_.devices.ownsSwitchInput)) {
        actionStatus_ = L"Take switch control before sending inputs."; return true;
    }
    if (parts[2] == "quick") {
        const std::map<std::string, quick_switch::Action> names{{"start", quick_switch::Action::Start},
            {"coin", quick_switch::Action::Coin}, {"select", quick_switch::Action::ServiceSelect},
            {"back", quick_switch::Action::ServiceBack}, {"minus", quick_switch::Action::ServiceMinus},
            {"plus", quick_switch::Action::ServicePlus}, {"left", quick_switch::Action::LeftFlipper},
            {"right", quick_switch::Action::RightFlipper}, {"action", quick_switch::Action::ActionButton}};
        std::vector<quick_switch::Candidate> candidates;
        for (const auto &row : frame_.switches) candidates.push_back({row.manualId, row.name});
        const auto found = quick_switch::resolve(names.at(parts[3]), candidates);
        if (found) send(owner, found->manualId, "tap");
        else actionStatus_ = L"The ordinary quick switch could not be identified. No switch was sent.";
    } else if (parts[2] == "bind" || parts[2] == "unbind") {
        const auto id = wide(parts[3]);
        if (parts[2] == "unbind") bindings_.erase(id);
        else {
            // Capture pumps a nested dialog loop. Revalidate the captured
            // game's token before applying its result to the live bindings.
            release(owner);
            const auto requested = token();
            std::wstring binding;
            const bool accepted = bindings::capture(window, false, &binding);
            synchronize(owner);
            if (accepted && token() == requested) bindings_[id] = binding;
            // The scope token retires on every bind outcome, including
            // cancellation or a session/ownership rejection before capture.
        }
    } else send(owner, wide(parts[3]), parts[2]);
    return true;
}

bool BrowserDiagnostics::binding(DiagnosticsHost *owner, const std::wstring &binding) {
    synchronize(owner);
    if (bindings::capturing() || frame_.view != "matrix" || !frame_.devices.connected ||
        !matchesSource() || !switchesAvailable_ || (frame_.remote && !frame_.devices.ownsSwitchInput)) return false;
    bool matched = false;
    for (const auto &[id, assigned] : bindings_)
        if (bindings::conflicts(binding, assigned)) { send(owner, id, "tap"); matched = true; }
    return matched;
}

browser_diagnostics::Frame BrowserDiagnostics::snapshot() const {
    auto frame = frame_;
    frame.token = token();
    frame.now = GetTickCount64();
    frame.matchingGame = matchesSource();
    frame.controllable = frame.devices.connected && switchesAvailable_ && matchesSource() &&
        frame.view == "matrix" && (!frame.remote || frame.devices.ownsSwitchInput);
    for (const auto &[id, binding] : bindings_)
        frame.bindings[id] = bindings::label(binding);
    frame.switchStatus = !actionStatus_.empty() ? actionStatus_ : !frame.devices.connected ? frame.devices.status :
        !matchesSource() ? L"Choose the active session's game before sending switches." :
        frame.remote && !frame.devices.ownsSwitchInput ? L"Following table input. Use Control switches to send inputs." :
        L"Tap, hold, or release a switch. Key bindings apply while Switch Matrix is open.";
    frame.inventoryStatus = !frame.devices.connected ? frame.devices.status :
        !frame.matchingGame ? L"Choose the active session's game to inspect its devices." :
        frame.activity.incomplete() ? L"Incomplete capture: events were lost or rewound. Counts are lower bounds. Reset activity to begin a new observation." :
        !frame.devices.deviceHealthKnown ? L"Observed activity only: this runtime does not report capture loss." :
        L"Activations count observed OFF-to-ON transitions since opening or Reset activity. Recent highlights persist 600 ms; STATE remains live. Motor direction rows may describe one mechanism.";
    return frame;
}

}  // namespace kiki::native::workspace
