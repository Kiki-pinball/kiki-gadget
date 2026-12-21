#include "ScenarioRunner.h"

#include <algorithm>
#include <cwchar>
#include <regex>
#include <utility>

namespace kiki::native::playtest {

Runner::Runner(RunnerOperations operations)
    : operations_(std::move(operations)) {}

Runner::~Runner() { releaseEverySwitchOwnedByThisRun(); }

bool Runner::start(const Action &action, std::uint64_t nowMilliseconds,
                   std::wstring *error) {
    stop({});
    if (!operations_.sessionIsAvailable ||
        !operations_.sessionIsAvailable()) {
        if (error) *error = L"Start a local ROM or attach to VPX first.";
        return false;
    }
    if (action.requiresLocalLighting &&
        (!operations_.localLightingIsAvailable ||
         !operations_.localLightingIsAvailable())) {
        if (error) *error = L"This lighting check requires a local ROM running in Gadget with current lamp levels available. Detach VPX and start the selected ROM first.";
        return false;
    }
    if (!action.unsupportedCommands.empty()) {
        if (error) {
            *error = L"This route still needs native evidence support for: ";
            for (std::size_t index = 0;
                 index < action.unsupportedCommands.size(); ++index) {
                if (index) *error += L", ";
                *error += action.unsupportedCommands[index];
            }
            *error += L". Nothing was skipped and no pass was reported.";
        }
        return false;
    }
    steps_ = action.steps;
    preserveSwitchesOnSuccess_ = action.preserveSwitchesOnSuccess;
    bool hasInputs = false;
    visitSwitchInputs(steps_, [&](std::wstring &) { hasInputs = true; return true; });
    if (hasInputs && operations_.readSwitchInventory) {
        std::vector<SwitchIdentity> inventory;
        if (!operations_.readSwitchInventory(&inventory, error) ||
            !mapSwitchInputs(steps_, inventory, error)) {
            steps_.clear();
            return false;
        }
    }
    for (const auto &coil : action.requiredCoils) {
        double ignored = 0;
        std::wstring failure;
        if (!operations_.readCurrentOutputValue ||
            !operations_.readCurrentOutputValue(L"COIL", coil, &ignored, &failure)) {
            if (error) *error = L"Required coil '" + coil +
                L"' is unavailable in this game. Check Device Inventory. No inputs were sent.";
            steps_.clear();
            return false;
        }
    }
    nextStepIndex_ = 0;
    nextActionAtMilliseconds_ = nowMilliseconds;
    running_ = true;
    outputWaitIsActive_ = false;
    outputBookmarks_.clear();
    displayWaitIsActive_ = false;
    displayBookmarks_.clear();
    diagnosticWaitIsActive_ = false;
    choiceWaitIsActive_ = false;
    currentOutputWaitIsActive_ = false;
    profileProbeWaitIsActive_ = false;
    pulseSequenceIsActive_ = false;
    pulseSequenceSwitchIsClosed_ = false;
    pulseSequenceEvidenceIsArmed_ = false;
    pulseSequenceHeldSwitchIsClosed_ = false;
    pulseSequenceClosedSwitch_.clear();
    status_ = L"Running";
    if (error) error->clear();
    return true;
}

bool Runner::fail(const std::wstring &message) {
    releaseEverySwitchOwnedByThisRun();
    steps_.clear();
    nextStepIndex_ = 0;
    nextActionAtMilliseconds_ = 0;
    waiting_ = false;
    outputWaitIsActive_ = false;
    outputBookmarks_.clear();
    displayWaitIsActive_ = false;
    displayBookmarks_.clear();
    diagnosticWaitIsActive_ = false;
    choiceWaitIsActive_ = false;
    currentOutputWaitIsActive_ = false;
    profileProbeWaitIsActive_ = false;
    pulseSequenceIsActive_ = false;
    pulseSequenceSwitchIsClosed_ = false;
    pulseSequenceEvidenceIsArmed_ = false;
    pulseSequenceHeldSwitchIsClosed_ = false;
    pulseSequenceClosedSwitch_.clear();
    running_ = false;
    status_ = message;
    return true;
}

void Runner::releaseEverySwitchOwnedByThisRun() {
    timelineActive_ = false;
    if (!operations_.setSwitch) return;
    std::wstring ignored;
    for (const auto &[id, closed] : timelineRestore_)
        operations_.setSwitch(id, closed, &ignored);
    timelineRestore_.clear();
    if (pulseSequenceSwitchIsClosed_ &&
        !pulseSequenceClosedSwitch_.empty())
        operations_.setSwitch(
            pulseSequenceClosedSwitch_, false, &ignored);
    if (pulseIsClosed_ && !pulsingSwitch_.empty())
        operations_.setSwitch(pulsingSwitch_, false, &ignored);
    for (const std::wstring &manualId : heldSwitches_)
        operations_.setSwitch(manualId, false, &ignored);
    pulseIsClosed_ = false;
    pulsingSwitch_.clear();
    heldSwitches_.clear();
    pulseSequenceSwitchIsClosed_ = false;
    pulseSequenceEvidenceIsArmed_ = false;
    pulseSequenceHeldSwitchIsClosed_ = false;
    pulseSequenceClosedSwitch_.clear();
}

void Runner::stop(const std::wstring &status) {
    cycle_ = {};
    releaseEverySwitchOwnedByThisRun();
    steps_.clear();
    nextStepIndex_ = 0;
    nextActionAtMilliseconds_ = 0;
    waiting_ = false;
    outputWaitIsActive_ = false;
    outputBookmarks_.clear();
    displayWaitIsActive_ = false;
    displayBookmarks_.clear();
    diagnosticWaitIsActive_ = false;
    choiceWaitIsActive_ = false;
    currentOutputWaitIsActive_ = false;
    profileProbeWaitIsActive_ = false;
    pulseSequenceIsActive_ = false;
    pulseSequenceSwitchIsClosed_ = false;
    pulseSequenceEvidenceIsArmed_ = false;
    pulseSequenceHeldSwitchIsClosed_ = false;
    pulseSequenceClosedSwitch_.clear();
    running_ = false;
    status_ = status;
}

void Runner::abandonBecauseSessionChanged() {
    timelineActive_ = false;
    timelineRestore_.clear();
    pulseIsClosed_ = false;
    pulsingSwitch_.clear();
    heldSwitches_.clear();
    steps_.clear();
    nextStepIndex_ = 0;
    nextActionAtMilliseconds_ = 0;
    waiting_ = false;
    outputWaitIsActive_ = false;
    outputBookmarks_.clear();
    displayWaitIsActive_ = false;
    displayBookmarks_.clear();
    diagnosticWaitIsActive_ = false;
    choiceWaitIsActive_ = false;
    currentOutputWaitIsActive_ = false;
    profileProbeWaitIsActive_ = false;
    pulseSequenceIsActive_ = false;
    pulseSequenceSwitchIsClosed_ = false;
    pulseSequenceClosedSwitch_.clear();
    running_ = false;
    status_ = L"Stopped because the runtime session changed.";
}

bool Runner::takeCheckpointCollectionChanged() {
    const bool changed = checkpointCollectionChanged_;
    checkpointCollectionChanged_ = false;
    return changed;
}

bool Runner::service(std::uint64_t nowMilliseconds) {
    if (!running_) return false;
    if (!operations_.sessionIsAvailable ||
        !operations_.sessionIsAvailable())
        return fail(L"Stopped because the runtime ended.");
    if (pulseSequenceIsActive_) return servicePulseSequence(nowMilliseconds);
    if (outputWaitIsActive_) return serviceOutputWait(nowMilliseconds);
    if (displayWaitIsActive_) return serviceDisplayWait(nowMilliseconds);
    if (nowMilliseconds < nextActionAtMilliseconds_) return false;
    if (pulseIsClosed_) {
        std::wstring error;
        if (!operations_.setSwitch ||
            !operations_.setSwitch(pulsingSwitch_, false, &error))
            return fail(L"Switch release failed: " + error);
        pulseIsClosed_ = false;
        pulsingSwitch_.clear();
        const int gapMilliseconds = steps_[nextStepIndex_].gapMs;
        ++nextStepIndex_;
        nextActionAtMilliseconds_ = nowMilliseconds +
            static_cast<std::uint64_t>(std::max(0, gapMilliseconds));
        return true;
    }
    if (waiting_) {
        waiting_ = false;
        ++nextStepIndex_;
        nextActionAtMilliseconds_ = nowMilliseconds;
        return true;
    }
    if (nextStepIndex_ >= steps_.size()) {
        // Completed physical transactions leave occupied devices occupied.
        // Transient pulses still go through the normal release path.
        if (preserveSwitchesOnSuccess_) heldSwitches_.clear();
        stop(L"Completed successfully.");
        return true;
    }

    if (steps_[nextStepIndex_].kind == StepKind::SwitchTimeline)
        return serviceSwitchTimeline(steps_[nextStepIndex_], nowMilliseconds);
    const Step step = steps_[nextStepIndex_];
    switch (step.kind) {
        case StepKind::Guard:
        case StepKind::RequireRunning:
        case StepKind::InspectDisplay:
        case StepKind::CycleDisplay:
            return serviceControlStep(step, nowMilliseconds);
        case StepKind::MarkOutput:
        case StepKind::WaitOutput:
        case StepKind::MarkDisplay:
        case StepKind::WaitDisplay:
            return serviceEvidenceStep(step, nowMilliseconds);
        case StepKind::InspectStartDiagnostics:
        case StepKind::WaitDeviceCount:
        case StepKind::WaitStartPhase:
        case StepKind::PulseDisplayChoice:
        case StepKind::PulseOutputChoice:
        case StepKind::PulseSequenceWaitOutput:
        case StepKind::PulseSequenceWaitDisplay:
        case StepKind::HoldPulseSequenceWaitOutput:
            return serviceInteractionStep(step, nowMilliseconds);
        case StepKind::WaitOutputState:
        case StepKind::ActivateOnOutput:
        case StepKind::AssertNoDrops:
        case StepKind::InspectIo:
        case StepKind::WaitProfileProbe:
        case StepKind::InspectOutputs:
        case StepKind::InspectEvents:
        case StepKind::InspectSwitchDiagnostics:
        case StepKind::AssertSwitch:
            return serviceStateStep(step, nowMilliseconds);
        default:
            return serviceBasicStep(step, nowMilliseconds);
    }
}

}  // namespace kiki::native::playtest
