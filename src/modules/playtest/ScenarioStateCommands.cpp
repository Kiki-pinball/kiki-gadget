#include "ScenarioCatalogDetail.h"

#include "../runtime/checkpoints/CheckpointName.h"

#include <algorithm>

namespace kiki::native::playtest::detail {

bool appendStateCommand(Action *action, const Command &command,
                        const UnsupportedCommand &unsupported) {
    const auto &argv = command.argv;
    const std::wstring &name = argv.front();
    if (name == L"assert-switch" && argv.size() == 3 &&
        (argv[2] == L"0" || argv[2] == L"1")) {
        Step step;
        step.kind = StepKind::AssertSwitch;
        step.manualId = argv[1];
        step.closed = argv[2] == L"1";
        action->steps.push_back(std::move(step));
    } else if (name == L"wait-output-state" && argv.size() == 3) {
            Step step;
            step.kind = StepKind::WaitOutputState;
            const bool valid = parseSeconds(argv[1], &step.timeoutMs) &&
                parseOutputConditions(argv[2], &step.outputConditions);
            if (!valid) unsupported(name);
            else action->steps.push_back(std::move(step));
        } else if (name == L"activate-on-output" &&
                   (argv.size() == 5 || argv.size() == 6)) {
            Step step;
            step.kind = StepKind::ActivateOnOutput;
            step.manualId = argv[1];
            step.outputConditions.push_back(
                {argv[2], argv[3], argv[4]});
            step.timeoutMs = 10000;
            const bool valid = argv.size() != 6 ||
                parseSeconds(argv[5], &step.timeoutMs);
            if (!valid) unsupported(name);
            else action->steps.push_back(std::move(step));
        } else if (name == L"hold-pulse-sequence-wait-output" &&
                   argv.size() >= 7 && argv.size() <= 13) {
            Step step;
            step.kind = StepKind::HoldPulseSequenceWaitOutput;
            step.manualId = argv[1];
            step.outputKind = argv[4];
            step.outputIdentity = argv[5];
            step.expectedOutputValue = argv[6];
            step.durationMs = 120;
            step.gapMs = 120;
            step.timeoutMs = 10000;
            bool valid = parseInteger(
                    argv[2], 0, 60000, &step.initialDelayMs) &&
                parseTimedSwitchPath(argv[3], &step.sequenceSwitches) &&
                (argv.size() < 8 || parseInteger(
                    argv[7], 0, 60000, &step.durationMs)) &&
                (argv.size() < 9 || parseInteger(
                    argv[8], 0, 60000, &step.gapMs)) &&
                (argv.size() < 10 || parseSeconds(
                    argv[9], &step.timeoutMs)) &&
                (argv.size() < 11 || parseInteger(
                    argv[10], 0, 60000, &step.settleMs)) &&
                (argv.size() < 12 || parseInteger(
                    argv[11], 0,
                    static_cast<int>(step.sequenceSwitches.size()),
                    &step.armPulseIndex)) &&
                (argv.size() < 13 || parseInteger(
                    argv[12], 0,
                    static_cast<int>(step.sequenceSwitches.size()),
                    &step.holdPulseIndex));
            if (!valid) unsupported(name);
            else action->steps.push_back(std::move(step));
        } else if (name == L"assert-no-drops" && argv.size() == 1) {
            Step step;
            step.kind = StepKind::AssertNoDrops;
            action->steps.push_back(std::move(step));
        } else if (name == L"wait-profile-probe" &&
                   (argv.size() == 3 || argv.size() == 4)) {
            Step step;
            step.kind = StepKind::WaitProfileProbe;
            step.profileProbeTag = argv[1];
            step.profileProbeExpectation = argv[2];
            step.timeoutMs = 10000;
            const bool valid = argv.size() != 4 ||
                parseSeconds(argv[3], &step.timeoutMs);
            if (!valid || step.profileProbeTag.empty() ||
                step.profileProbeExpectation.empty())
                unsupported(name);
            else action->steps.push_back(std::move(step));
        } else if (name == L"outputs" && argv.size() == 4) {
            Step step;
            step.kind = StepKind::InspectOutputs;
            step.inspectionArguments.assign(argv.begin() + 1, argv.end());
            action->steps.push_back(std::move(step));
        } else if (name == L"events" && argv.size() == 4) {
            Step step;
            step.kind = StepKind::InspectEvents;
            step.inspectionArguments.assign(argv.begin() + 1, argv.end());
            action->steps.push_back(std::move(step));
        } else if (name == L"io" && argv.size() == 1) {
            Step step;
            step.kind = StepKind::InspectIo;
            action->steps.push_back(std::move(step));
        } else if (name == L"switch-diag" && argv.size() == 2) {
            Step step;
            step.kind = StepKind::InspectSwitchDiagnostics;
            step.manualId = argv[1];
            action->steps.push_back(std::move(step));
    } else {
        return false;
    }
    return true;
}

}  // namespace kiki::native::playtest::detail
