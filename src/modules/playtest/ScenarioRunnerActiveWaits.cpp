#include "ScenarioRunner.h"

#include <algorithm>
#include <cwchar>
#include <regex>
#include <utility>

namespace kiki::native::playtest {

bool Runner::readOutputEvidence(std::uint64_t after,
                                std::vector<ObservedOutputChange> *changes) {
    if (operations_.readOutputChangesAfter) {
        std::wstring error;
        if (operations_.readOutputChangesAfter(after, changes, &error)) return true;
        fail(L"Output evidence is incomplete: " + error);
        return false;
    }
    if (!operations_.outputChangesAfter) {
        fail(L"The active session cannot provide output evidence.");
        return false;
    }
    *changes = operations_.outputChangesAfter(after);
    return true;
}

bool Runner::servicePulseSequence(std::uint64_t nowMilliseconds) {
    const Step &sequence = steps_[nextStepIndex_];
        bool evidenceMatched = false;
        if ((sequence.kind == StepKind::PulseSequenceWaitOutput ||
             sequence.kind == StepKind::HoldPulseSequenceWaitOutput) &&
            pulseSequenceEvidenceIsArmed_) {
            std::vector<ObservedOutputChange> changes;
            if (!readOutputEvidence(pulseSequenceEvidenceCursor_, &changes)) return true;
            for (const ObservedOutputChange &change : changes) {
                pulseSequenceEvidenceCursor_ = std::max(
                    pulseSequenceEvidenceCursor_, change.sequence);
                const auto same = [](const std::wstring &left,
                                     const std::wstring &right) {
                    return _wcsicmp(left.c_str(), right.c_str()) == 0;
                };
                if (same(change.kind, sequence.outputKind) &&
                    (same(change.manualId, sequence.outputIdentity) ||
                     same(change.name, sequence.outputIdentity)) &&
                    outputValueMatchesExpectation(
                        change.value, sequence.expectedOutputValue)) {
                    evidenceMatched = true;
                    break;
                }
            }
        } else if (sequence.kind == StepKind::PulseSequenceWaitDisplay) {
            if (!operations_.displayTextAfter)
                return fail(L"The active session cannot provide display-text evidence.");
            try {
                const std::wregex pattern(sequence.displayPattern);
                for (const ObservedDisplayTextSnapshot &snapshot :
                     operations_.displayTextAfter(
                         pulseSequenceEvidenceCursor_)) {
                    pulseSequenceEvidenceCursor_ = std::max(
                        pulseSequenceEvidenceCursor_, snapshot.sequence);
                    if (std::any_of(
                            snapshot.items.begin(), snapshot.items.end(),
                            [&](const std::wstring &item) {
                                return std::regex_search(item, pattern);
                            })) {
                        evidenceMatched = true;
                        break;
                    }
                }
            } catch (const std::regex_error &) {
                return fail(L"Invalid sequence display expression: " +
                            sequence.displayPattern);
            }
        }
        if (evidenceMatched) {
            if (pulseSequenceSwitchIsClosed_) {
                std::wstring error;
                if (!operations_.setSwitch(
                        pulseSequenceClosedSwitch_, false, &error))
                    return fail(L"Switch release failed: " + error);
            }
            if (pulseSequenceHeldSwitchIsClosed_) {
                std::wstring error;
                if (!operations_.setSwitch(
                        sequence.manualId, false, &error))
                    return fail(L"Held switch release failed: " + error);
                heldSwitches_.erase(sequence.manualId);
            }
            pulseSequenceIsActive_ = false;
            pulseSequenceSwitchIsClosed_ = false;
            pulseSequenceHeldSwitchIsClosed_ = false;
            pulseSequenceEvidenceIsArmed_ = false;
            pulseSequenceClosedSwitch_.clear();
            ++nextStepIndex_;
            nextActionAtMilliseconds_ = nowMilliseconds +
                static_cast<std::uint64_t>(
                    std::max(0, sequence.settleMs));
            status_ = L"Running";
            return true;
        }
        if (nowMilliseconds >= pulseSequenceDeadlineMilliseconds_)
            return fail(sequence.kind != StepKind::PulseSequenceWaitDisplay
                ? L"Timed out before the switch sequence produced the required output."
                : L"Timed out before the switch sequence produced the required display text.");
        if (nowMilliseconds < nextActionAtMilliseconds_) return false;
        if (pulseSequenceSwitchIsClosed_) {
            std::wstring error;
            if (!operations_.setSwitch(
                    pulseSequenceClosedSwitch_, false, &error))
                return fail(L"Switch release failed: " + error);
            pulseSequenceSwitchIsClosed_ = false;
            pulseSequenceClosedSwitch_.clear();
            pulseSequenceBeforeDelayApplied_ = false;
            ++pulseSequenceSwitchIndex_;
            nextActionAtMilliseconds_ = nowMilliseconds +
                static_cast<std::uint64_t>(std::max(0, sequence.gapMs));
            return true;
        }
        if (pulseSequenceSwitchIndex_ < sequence.sequenceSwitches.size()) {
            const TimedSwitch &selected =
                sequence.sequenceSwitches[pulseSequenceSwitchIndex_];
            if (!pulseSequenceBeforeDelayApplied_ && selected.beforeMs > 0) {
                pulseSequenceBeforeDelayApplied_ = true;
                nextActionAtMilliseconds_ = nowMilliseconds +
                    static_cast<std::uint64_t>(selected.beforeMs);
                return true;
            }
            std::wstring error;
            const int pulseNumber =
                static_cast<int>(pulseSequenceSwitchIndex_) + 1;
            if (sequence.kind == StepKind::HoldPulseSequenceWaitOutput &&
                sequence.holdPulseIndex == pulseNumber &&
                !pulseSequenceHeldSwitchIsClosed_) {
                if (!operations_.setSwitch(sequence.manualId, true, &error))
                    return fail(L"Deferred held switch failed: " + error);
                pulseSequenceHeldSwitchIsClosed_ = true;
                heldSwitches_.insert(sequence.manualId);
            }
            if (sequence.kind == StepKind::HoldPulseSequenceWaitOutput &&
                sequence.armPulseIndex == pulseNumber) {
                if (!operations_.outputChangeCursor)
                    return fail(L"The active session cannot arm output evidence.");
                pulseSequenceEvidenceCursor_ =
                    operations_.outputChangeCursor();
                pulseSequenceEvidenceIsArmed_ = true;
            }
            if (!operations_.setSwitch(selected.manualId, true, &error))
                return fail(L"Switch sequence failed: " + error);
            pulseSequenceSwitchIsClosed_ = true;
            pulseSequenceClosedSwitch_ = selected.manualId;
            nextActionAtMilliseconds_ = nowMilliseconds +
                static_cast<std::uint64_t>(
                    std::max(0, sequence.durationMs));
            return true;
        }
        return false;
}

bool Runner::serviceOutputWait(std::uint64_t nowMilliseconds) {
        std::vector<ObservedOutputChange> changes;
        if (!readOutputEvidence(outputWaitAfterSequence_, &changes)) return true;
        for (const ObservedOutputChange &change : changes) {
            outputWaitAfterSequence_ = std::max(
                outputWaitAfterSequence_, change.sequence);
            if (!outputChangeMatchesPendingExpectation(change)) continue;
            outputWaitIsActive_ = false;
            ++nextStepIndex_;
            nextActionAtMilliseconds_ = nowMilliseconds;
            status_ = L"Running";
            return true;
        }
        if (nowMilliseconds >= outputWaitDeadlineMilliseconds_)
            return fail(L"Timed out waiting for " + outputWaitKind_ + L" " +
                        outputWaitIdentity_ + L" to become " +
                        expectedOutputValue_ + L".");
        return false;
}

bool Runner::serviceDisplayWait(std::uint64_t nowMilliseconds) {
        if (!operations_.displayTextAfter)
            return fail(L"The active session cannot provide display-text evidence.");
        for (const ObservedDisplayTextSnapshot &snapshot :
             operations_.displayTextAfter(displayWaitAfterSequence_)) {
            displayWaitAfterSequence_ = std::max(
                displayWaitAfterSequence_, snapshot.sequence);
            if (!displayTextSnapshotMatchesPendingExpectation(snapshot))
                continue;
            displayWaitIsActive_ = false;
            ++nextStepIndex_;
            nextActionAtMilliseconds_ = nowMilliseconds;
            status_ = L"Running";
            return true;
        }
        if (nowMilliseconds >= displayWaitDeadlineMilliseconds_)
            return fail(displayWaitPattern_.empty()
                ? L"Timed out waiting for semantic display text."
                : L"Timed out waiting for display text matching: " +
                    displayWaitPattern_);
        return false;
}

}  // namespace kiki::native::playtest
