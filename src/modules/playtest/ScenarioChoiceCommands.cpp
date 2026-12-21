#include "ScenarioCatalogDetail.h"

#include "../runtime/checkpoints/CheckpointName.h"

#include <algorithm>

namespace kiki::native::playtest::detail {

bool appendChoiceCommand(Action *action, const Command &command,
                        const UnsupportedCommand &unsupported) {
    const auto &argv = command.argv;
    const std::wstring &name = argv.front();
    if (name == L"cycle-display-last" && argv.size() >= 9 && argv.size() <= 11) {
        Step step;
        step.kind = StepKind::CycleDisplay;
        step.manualId = argv[2];
        step.candidatePattern = argv[7];
        step.displayPattern = argv[8];
        if (argv.size() >= 10) step.anchorPattern = argv[9];
        const bool valid = parseSeconds(argv[1], &step.timeoutMs) &&
            parseInteger(argv[3], 20, 10000, &step.durationMs) &&
            parseInteger(argv[4], 0, 60000, &step.settleMs) &&
            parseInteger(argv[5], 0, 64, &step.maxCycleSteps) &&
            parseInteger(argv[6], 1, 64, &step.minCandidates) &&
            (argv.size() < 11 || parseInteger(argv[10], 1, 64, &step.tailCount)) &&
            step.tailCount <= step.minCandidates - !step.anchorPattern.empty();
        if (!valid) unsupported(name); else action->steps.push_back(std::move(step));
    } else if (name == L"pulse-output-choice-all" && argv.size() >= 6 && (argv.size() - 4) % 2 == 0) {
        Step step;
        step.kind = StepKind::PulseOutputChoice;
        bool valid = parseSeconds(argv[1], &step.timeoutMs) &&
            parseInteger(argv[2], 20, 10000, &step.durationMs) &&
            parseInteger(argv[3], 0, 60000, &step.settleMs);
        for (std::size_t i = 4; i < argv.size(); i += 2) {
            OutputPulseChoice choice;
            valid = valid && parseOutputConditions(argv[i], &choice.conditions) &&
                parseTimedSwitchPath(argv[i+1], &choice.switches);
            step.outputChoices.push_back(std::move(choice));
        }
        if (!valid) unsupported(name); else action->steps.push_back(std::move(step));
    } else if (name == L"pulse-display-choice" && argv.size() >= 6 &&
                   ((argv.size() - 4u) % 2u) == 0u) {
            int timeout = 0, hold = 0, settle = 0;
            Step step;
            step.kind = StepKind::PulseDisplayChoice;
            if (!parseSeconds(argv[1], &timeout) ||
                !parseInteger(argv[2], 0, 60000, &hold) ||
                !parseInteger(argv[3], 0, 60000, &settle)) {
                unsupported(name);
                return true;
            }
            step.timeoutMs = timeout;
            step.durationMs = hold;
            step.settleMs = settle;
            bool valid = true;
            for (std::size_t index = 4; index < argv.size(); index += 2) {
                DisplayPulseChoice choice;
                choice.pattern = argv[index];
                valid = valid && parseTimedSwitchPath(
                    argv[index + 1], &choice.switches);
                step.displayChoices.push_back(std::move(choice));
            }
            if (!valid) unsupported(name);
            else action->steps.push_back(std::move(step));
        } else if (name == L"pulse-output-choice" && argv.size() >= 8 &&
                   ((argv.size() - 4u) % 4u) == 0u) {
            int timeout = 0, hold = 0, settle = 0;
            Step step;
            step.kind = StepKind::PulseOutputChoice;
            if (!parseSeconds(argv[1], &timeout) ||
                !parseInteger(argv[2], 0, 60000, &hold) ||
                !parseInteger(argv[3], 0, 60000, &settle)) {
                unsupported(name);
                return true;
            }
            step.timeoutMs = timeout;
            step.durationMs = hold;
            step.settleMs = settle;
            bool valid = true;
            for (std::size_t index = 4; index < argv.size(); index += 4) {
                OutputPulseChoice choice;
                choice.kind = argv[index];
                choice.identity = argv[index + 1];
                choice.expectedValue = argv[index + 2];
                valid = valid && parseTimedSwitchPath(
                    argv[index + 3], &choice.switches);
                step.outputChoices.push_back(std::move(choice));
            }
            if (!valid) unsupported(name);
            else action->steps.push_back(std::move(step));
        } else if (name == L"pulse-sequence-wait-output" &&
                   argv.size() >= 5 && argv.size() <= 8) {
            Step step;
            step.kind = StepKind::PulseSequenceWaitOutput;
            step.outputKind = argv[2];
            step.outputIdentity = argv[3];
            step.expectedOutputValue = argv[4];
            step.durationMs = 120;
            step.gapMs = 120;
            step.timeoutMs = 10000;
            const bool valid = parseTimedSwitchPath(
                argv[1], &step.sequenceSwitches) &&
                (argv.size() < 6 || parseInteger(
                    argv[5], 0, 60000, &step.durationMs)) &&
                (argv.size() < 7 || parseInteger(
                    argv[6], 0, 60000, &step.gapMs)) &&
                (argv.size() < 8 || parseSeconds(
                    argv[7], &step.timeoutMs));
            if (!valid) unsupported(name);
            else action->steps.push_back(std::move(step));
        } else if (name == L"pulse-sequence-wait-display" &&
                   argv.size() >= 3 && argv.size() <= 6) {
            Step step;
            step.kind = StepKind::PulseSequenceWaitDisplay;
            step.displayPattern = argv[2];
            step.durationMs = 120;
            step.gapMs = 120;
            step.timeoutMs = 10000;
            const bool valid = parseTimedSwitchPath(
                argv[1], &step.sequenceSwitches) &&
                (argv.size() < 4 || parseInteger(
                    argv[3], 0, 60000, &step.durationMs)) &&
                (argv.size() < 5 || parseInteger(
                    argv[4], 0, 60000, &step.gapMs)) &&
                (argv.size() < 6 || parseSeconds(
                    argv[5], &step.timeoutMs));
            if (!valid) unsupported(name);
            else action->steps.push_back(std::move(step));
    } else {
        return false;
    }
    return true;
}

}  // namespace kiki::native::playtest::detail
