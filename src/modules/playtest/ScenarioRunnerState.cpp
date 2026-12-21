#include "ScenarioRunner.h"

#include <algorithm>
#include <cwchar>
#include <regex>
#include <utility>

namespace kiki::native::playtest {

bool Runner::serviceStateStep(const Step &step,
                              std::uint64_t nowMilliseconds) {
    if (step.kind == StepKind::AssertSwitch) {
        bool closed = false;
        std::wstring error;
        if (!operations_.readSwitchVisible ||
            !operations_.readSwitchVisible(step.manualId, &closed, &error))
            return fail(L"Cannot verify switch " + step.manualId + L": " + error);
        if (closed != step.closed)
            return fail(L"Switch " + step.manualId + L" should be " +
                (step.closed ? L"closed." : L"open."));
        ++nextStepIndex_;
        nextActionAtMilliseconds_ = nowMilliseconds;
        return true;
    }
    if (step.kind == StepKind::WaitOutputState ||
        step.kind == StepKind::ActivateOnOutput) {
        if (!operations_.readCurrentOutputValues)
            return fail(L"The active session cannot verify current output state.");
        if (!currentOutputWaitIsActive_) {
            currentOutputWaitIsActive_ = true;
            currentOutputWaitDeadlineMilliseconds_ = nowMilliseconds +
                static_cast<std::uint64_t>(std::max(0, step.timeoutMs));
        }
        std::vector<double> values;
        std::wstring ignored;
        bool allMatched = !step.outputConditions.empty() &&
            operations_.readCurrentOutputValues(
                step.outputConditions, &values, &ignored) &&
            values.size() == step.outputConditions.size();
        for (std::size_t index = 0; allMatched && index < values.size();
             ++index)
            allMatched = outputValueMatchesExpectation(
                values[index], step.outputConditions[index].expectedValue);
        if (allMatched) {
            currentOutputWaitIsActive_ = false;
            if (step.kind == StepKind::ActivateOnOutput) {
                std::wstring error;
                if (!operations_.setSwitch ||
                    !operations_.setSwitch(step.manualId, true, &error))
                    return fail(L"Conditional switch activation failed: " +
                                error);
                heldSwitches_.insert(step.manualId);
            }
            ++nextStepIndex_;
            nextActionAtMilliseconds_ = nowMilliseconds;
            status_ = L"Running";
            return true;
        }
        if (nowMilliseconds >= currentOutputWaitDeadlineMilliseconds_)
            return fail(step.kind == StepKind::ActivateOnOutput
                ? L"Timed out before the output condition activated switch " +
                    step.manualId + L"."
                : L"Timed out waiting for the required current output state.");
        nextActionAtMilliseconds_ = nowMilliseconds + 20;
        status_ = L"Waiting for current output state";
        return true;
    }
    if (step.kind == StepKind::AssertNoDrops ||
        step.kind == StepKind::InspectIo) {
        if (!operations_.readScenarioHealth)
            return fail(L"The active session cannot provide runtime loss counters.");
        ObservedScenarioHealth health;
        std::wstring error;
        if (!operations_.readScenarioHealth(&health, &error) ||
            !health.conclusive)
            return fail(L"Runtime loss counters are inconclusive: " + error);
        if (step.kind == StepKind::AssertNoDrops && !health.losses.empty()) {
            std::wstring detail;
            for (const std::wstring &loss : health.losses) {
                if (!detail.empty()) detail += L", ";
                detail += loss;
            }
            return fail(L"Runtime loss counters are nonzero: " + detail);
        }
        ++nextStepIndex_;
        nextActionAtMilliseconds_ = nowMilliseconds;
        return true;
    }
    if (step.kind == StepKind::WaitProfileProbe) {
        if (!operations_.readProfileProbe)
            return fail(L"The active session cannot provide profile probes.");
        if (!profileProbeWaitIsActive_) {
            profileProbeWaitIsActive_ = true;
            profileProbeWaitDeadlineMilliseconds_ = nowMilliseconds +
                static_cast<std::uint64_t>(std::max(0, step.timeoutMs));
        }
        ObservedProfileProbe probe;
        std::wstring ignored;
        const bool read = operations_.readProfileProbe(
            step.profileProbeTag, &probe, &ignored);
        if (read && probe.conclusive && !probe.found)
            return fail(L"Unknown profile probe: " + step.profileProbeTag);
        bool matched = false;
        if (read && probe.conclusive && probe.found && probe.valid) {
            const std::wstring &expectation = step.profileProbeExpectation;
            wchar_t *end = nullptr;
            const unsigned long long numeric = std::wcstoull(
                expectation.c_str(), &end, 0);
            if (_wcsicmp(expectation.c_str(), L"*") == 0)
                matched = true;
            else if (_wcsicmp(expectation.c_str(), L"nonzero") == 0)
                matched = probe.value != 0;
            else if (end && end != expectation.c_str() && *end == L'\0')
                matched = probe.value == numeric;
            else
                matched = _wcsicmp(
                    probe.label.c_str(), expectation.c_str()) == 0;
        }
        if (matched) {
            profileProbeWaitIsActive_ = false;
            ++nextStepIndex_;
            nextActionAtMilliseconds_ = nowMilliseconds;
            status_ = L"Running";
            return true;
        }
        if (nowMilliseconds >= profileProbeWaitDeadlineMilliseconds_)
            return fail(L"Timed out waiting for profile probe " +
                        step.profileProbeTag + L" = " +
                        step.profileProbeExpectation + L".");
        nextActionAtMilliseconds_ = nowMilliseconds + 50;
        status_ = L"Waiting for profile probe " + step.profileProbeTag;
        return true;
    }
    if (step.kind == StepKind::InspectOutputs) {
        if (!operations_.readCurrentOutputValue ||
            step.inspectionArguments.size() != 3u)
            return fail(L"Output inspection is unavailable.");
        double ignoredValue = 0;
        std::wstring error;
        if (!operations_.readCurrentOutputValue(
                step.inspectionArguments[0], step.inspectionArguments[2],
                &ignoredValue, &error))
            return fail(L"Output inspection failed: " + error);
        ++nextStepIndex_;
        nextActionAtMilliseconds_ = nowMilliseconds;
        return true;
    }
    if (step.kind == StepKind::InspectEvents) {
        if (!operations_.outputChangesAfter)
            return fail(L"Output-event inspection is unavailable.");
        (void)operations_.outputChangesAfter(0);
        ++nextStepIndex_;
        nextActionAtMilliseconds_ = nowMilliseconds;
        return true;
    }
    if (step.kind == StepKind::InspectSwitchDiagnostics) {
        if (!operations_.readSwitchDiagnostics)
            return fail(L"Switch diagnostics are unavailable.");
        std::wstring error;
        if (!operations_.readSwitchDiagnostics(step.manualId, &error))
            return fail(L"Switch diagnostics failed: " + error);
        ++nextStepIndex_;
        nextActionAtMilliseconds_ = nowMilliseconds;
        return true;
    }
    return false;
}

}  // namespace kiki::native::playtest
