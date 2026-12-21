#include "ScenarioRunner.h"

#include <algorithm>
#include <cwchar>
#include <regex>
#include <utility>

namespace kiki::native::playtest {

bool Runner::serviceInteractionStep(const Step &step,
                                    std::uint64_t nowMilliseconds) {
    if (step.kind == StepKind::InspectStartDiagnostics) {
        if (operations_.readStartDiagnostics) {
            ObservedStartDiagnostics ignored;
            std::wstring ignoredError;
            (void)operations_.readStartDiagnostics(&ignored, &ignoredError);
        }
        ++nextStepIndex_;
        nextActionAtMilliseconds_ = nowMilliseconds;
        return true;
    }
    if (step.kind == StepKind::WaitDeviceCount ||
        step.kind == StepKind::WaitStartPhase) {
        if (!operations_.readStartDiagnostics)
            return fail(L"The active session cannot provide verified Start diagnostics.");
        if (!diagnosticWaitIsActive_) {
            diagnosticWaitIsActive_ = true;
            diagnosticWaitDeadlineMilliseconds_ = nowMilliseconds +
                static_cast<std::uint64_t>(std::max(0, step.timeoutMs));
        }
        ObservedStartDiagnostics diagnostics;
        std::wstring diagnosticsError;
        const bool available = operations_.readStartDiagnostics(
            &diagnostics, &diagnosticsError);
        if (available && step.kind == StepKind::WaitStartPhase &&
            diagnostics.phaseMask == step.expectedStartPhase) {
            diagnosticWaitIsActive_ = false;
            ++nextStepIndex_;
            nextActionAtMilliseconds_ = nowMilliseconds;
            status_ = L"Running";
            return true;
        }
        if (available && step.kind == StepKind::WaitDeviceCount) {
            const auto device = std::find_if(
                diagnostics.devices.begin(), diagnostics.devices.end(),
                [&](const ObservedBallDeviceCount &candidate) {
                    return candidate.index == step.deviceIndex;
                });
            if (device == diagnostics.devices.end())
                return fail(L"Device " + std::to_wstring(step.deviceIndex) +
                            L" is unavailable in verified Start diagnostics.");
            if (device->count == step.expectedDeviceCount) {
                diagnosticWaitIsActive_ = false;
                ++nextStepIndex_;
                nextActionAtMilliseconds_ = nowMilliseconds;
                status_ = L"Running";
                return true;
            }
        }
        if (nowMilliseconds >= diagnosticWaitDeadlineMilliseconds_)
            return fail(step.kind == StepKind::WaitStartPhase
                ? L"Timed out waiting for Start phase mask " +
                    std::to_wstring(step.expectedStartPhase) + L"."
                : L"Timed out waiting for device " +
                    std::to_wstring(step.deviceIndex) + L" count " +
                    std::to_wstring(step.expectedDeviceCount) + L".");
        nextActionAtMilliseconds_ = nowMilliseconds + 50;
        status_ = step.kind == StepKind::WaitStartPhase
            ? L"Waiting for Start phase " +
                std::to_wstring(step.expectedStartPhase)
            : L"Waiting for device " + std::to_wstring(step.deviceIndex) +
                L" count " + std::to_wstring(step.expectedDeviceCount);
        return true;
    }
    if (step.kind == StepKind::PulseDisplayChoice ||
        step.kind == StepKind::PulseOutputChoice) {
        if (!choiceWaitIsActive_) {
            choiceWaitIsActive_ = true;
            choiceWaitDeadlineMilliseconds_ = nowMilliseconds +
                static_cast<std::uint64_t>(std::max(0, step.timeoutMs));
        }
        const std::vector<TimedSwitch> *selected = nullptr;
        if (step.kind == StepKind::PulseDisplayChoice) {
            if (!operations_.displayTextAfter)
                return fail(L"The active session cannot provide display-text choices.");
            const auto history = operations_.displayTextAfter(0);
            // A mode can finish while its next adaptive shot is waiting. The
            // headless client checks this loop exit before sending another shot.
            if (nextStepIndex_ + 1 < steps_.size() && !history.empty()) {
                const auto &terminal = steps_[nextStepIndex_ + 1];
                if (terminal.kind == StepKind::Guard && terminal.eventIndex == step.eventIndex &&
                    terminal.guardMode == L"skip_when" && terminal.conditionType == L"display_text") {
                    try {
                        const std::wregex pattern(terminal.displayPattern);
                        if (std::any_of(history.back().items.begin(), history.back().items.end(),
                            [&](const auto &item) { return std::regex_search(item, pattern); })) {
                            const auto target = terminal.skipToEvent;
                            do { ++nextStepIndex_; }
                            while (nextStepIndex_ < steps_.size() && steps_[nextStepIndex_].eventIndex < target);
                            choiceWaitIsActive_ = false;
                            nextActionAtMilliseconds_ = nowMilliseconds;
                            return true;
                        }
                    } catch (const std::regex_error &) {
                        return fail(L"Invalid loop display expression.");
                    }
                }
            }
            if (!history.empty()) {
                const auto &latest = history.back();
                for (const DisplayPulseChoice &choice : step.displayChoices) {
                    try {
                        const std::wregex pattern(choice.pattern);
                        if (std::any_of(latest.items.begin(), latest.items.end(),
                            [&](const std::wstring &item) {
                                return std::regex_search(item, pattern);
                            })) {
                            selected = &choice.switches;
                            break;
                        }
                    } catch (const std::regex_error &) {
                        return fail(L"Invalid display choice expression: " +
                                    choice.pattern);
                    }
                }
            }
        } else {
            if (!operations_.readCurrentOutputValue)
                return fail(L"The active session cannot provide output choices.");
            for (const OutputPulseChoice &choice : step.outputChoices) {
                if (!choice.conditions.empty()) {
                    std::vector<double> values;
                    std::wstring error;
                    if (!operations_.readCurrentOutputValues ||
                        !operations_.readCurrentOutputValues(choice.conditions, &values, &error) ||
                        values.size() != choice.conditions.size())
                        return fail(L"Cannot read compound output choice: " + error);
                    bool matched = true;
                    for (std::size_t i = 0; i < values.size(); ++i)
                        matched &= outputValueMatchesExpectation(values[i], choice.conditions[i].expectedValue);
                    if (matched) { selected = &choice.switches; break; }
                    continue;
                }
                double value = 0;
                std::wstring ignored;
                if (operations_.readCurrentOutputValue(
                        choice.kind, choice.identity, &value, &ignored) &&
                    outputValueMatchesExpectation(
                        value, choice.expectedValue)) {
                    selected = &choice.switches;
                    break;
                }
            }
        }
        if (selected) {
            choiceWaitIsActive_ = false;
            replaceCurrentChoiceWithSelectedSwitchPath(
                *selected, step.durationMs, step.settleMs);
            nextActionAtMilliseconds_ = nowMilliseconds;
            status_ = L"Running";
            return true;
        }
        if (nowMilliseconds >= choiceWaitDeadlineMilliseconds_)
            return fail(step.kind == StepKind::PulseDisplayChoice
                ? L"Timed out waiting for a matching display choice."
                : L"Timed out waiting for a matching output choice.");
        nextActionAtMilliseconds_ = nowMilliseconds + 20;
        status_ = step.kind == StepKind::PulseDisplayChoice
            ? L"Waiting for a display choice"
            : L"Waiting for an output choice";
        return true;
    }
    if (step.kind == StepKind::PulseSequenceWaitOutput ||
        step.kind == StepKind::PulseSequenceWaitDisplay ||
        step.kind == StepKind::HoldPulseSequenceWaitOutput) {
        if (!operations_.setSwitch || step.sequenceSwitches.empty())
            return fail(L"The switch-and-evidence sequence is incomplete.");
        if (step.kind != StepKind::PulseSequenceWaitDisplay) {
            if (!operations_.outputChangeCursor)
                return fail(L"The active session cannot bookmark output evidence.");
            pulseSequenceEvidenceCursor_ = operations_.outputChangeCursor();
        } else {
            if (!operations_.displayTextCursor)
                return fail(L"The active session cannot bookmark display text.");
            try { (void)std::wregex(step.displayPattern); }
            catch (const std::regex_error &) {
                return fail(L"Invalid sequence display expression: " +
                            step.displayPattern);
            }
            pulseSequenceEvidenceCursor_ = operations_.displayTextCursor();
        }
        pulseSequenceIsActive_ = true;
        pulseSequenceSwitchIsClosed_ = false;
        pulseSequenceClosedSwitch_.clear();
        pulseSequenceBeforeDelayApplied_ = false;
        pulseSequenceSwitchIndex_ = 0;
        pulseSequenceEvidenceIsArmed_ =
            step.kind != StepKind::HoldPulseSequenceWaitOutput ||
            step.armPulseIndex == 0;
        pulseSequenceHeldSwitchIsClosed_ = false;
        if (step.kind == StepKind::HoldPulseSequenceWaitOutput &&
            step.holdPulseIndex == 0) {
            std::wstring error;
            if (!operations_.setSwitch(step.manualId, true, &error))
                return fail(L"Held switch failed: " + error);
            pulseSequenceHeldSwitchIsClosed_ = true;
            heldSwitches_.insert(step.manualId);
        }
        pulseSequenceDeadlineMilliseconds_ = nowMilliseconds +
            static_cast<std::uint64_t>(std::max(0, step.timeoutMs));
        nextActionAtMilliseconds_ = nowMilliseconds +
            static_cast<std::uint64_t>(std::max(0, step.initialDelayMs));
        status_ = L"Running switch sequence with causal evidence";
        return true;
    }
    return false;
}

}  // namespace kiki::native::playtest
