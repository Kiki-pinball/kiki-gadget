#include "ScenarioCatalogDetail.h"

#include "../runtime/checkpoints/CheckpointName.h"

#include <algorithm>

namespace kiki::native::playtest::detail {

bool appendBasicCommand(Action *action, const Command &command,
                        const UnsupportedCommand &unsupported) {
    const auto &argv = command.argv;
    const std::wstring &name = argv.front();
            if ((name == L"assert-state" && argv.size() == 2 && argv[1] == L"RUNNING") ||
                (name == L"wait-state" && argv.size() == 3 && argv[1] == L"RUNNING")) {
                Step step;
                step.kind = StepKind::RequireRunning;
                if (argv.size() == 3 && !parseSeconds(argv[2], &step.timeoutMs)) {
                    unsupported(name); return true;
                }
                action->steps.push_back(step);
            } else if (name == L"display-text-lines" && argv.size() <= 2) {
                Step step;
                step.kind = StepKind::InspectDisplay;
                step.displayPattern = argv.size() == 2 ? argv[1] : L".*";
                action->steps.push_back(step);
            } else if (name == L"sleep" && argv.size() == 2) {
            int duration = 0;
            if (!parseSeconds(argv[1], &duration)) { unsupported(name); return true; }
            action->steps.push_back(
                {StepKind::Wait, {}, duration, 0, false, {}});
        } else if (name == L"pulse" && argv.size() >= 2 && argv.size() <= 3) {
            int hold = 120;
            if (argv.size() == 3 && !parseInteger(argv[2], 20, 10000, &hold)) {
                unsupported(name); return true;
            }
            action->steps.push_back(
                {StepKind::Pulse, argv[1], hold, 0, false, {}});
        } else if (name == L"sw" && argv.size() == 3 &&
                   (argv[2] == L"0" || argv[2] == L"1")) {
            action->steps.push_back(
                {StepKind::Set, argv[1], 0, 0, argv[2] == L"1", {}});
        } else if (name == L"pulse-many" && argv.size() == 5) {
            int count = 0, hold = 0, gap = 0;
            if (!parseInteger(argv[2], 1, 10000, &count) ||
                !parseInteger(argv[3], 20, 10000, &hold) ||
                !parseInteger(argv[4], 0, 60000, &gap)) {
                unsupported(name); return true;
            }
            for (int index = 0; index < count; ++index)
                action->steps.push_back(
                    {StepKind::Pulse, argv[1], hold, gap, false, {}});
        } else if (name == L"sw-batch" && argv.size() >= 3 &&
                   (argv.size() & 1u) == 1u) {
            bool valid = true;
            for (std::size_t index = 1; index < argv.size(); index += 2)
                valid = valid && (argv[index + 1] == L"0" ||
                                  argv[index + 1] == L"1");
            if (!valid) { unsupported(name); return true; }
            for (std::size_t index = 1; index < argv.size(); index += 2)
                action->steps.push_back({StepKind::Set, argv[index], 0, 0,
                    argv[index + 1] == L"1", {}});
        } else if ((name == L"checkpoint-save" ||
                    name == L"checkpoint-load" ||
                    name == L"checkpoint-drop") && argv.size() == 2 &&
                   checkpoint::isValidName(argv[1])) {
            const StepKind kind = name == L"checkpoint-save"
                ? StepKind::CheckpointSave
                : name == L"checkpoint-load"
                ? StepKind::CheckpointRestore : StepKind::CheckpointDrop;
            action->steps.push_back({kind, {}, 0, 0, false, argv[1]});
        } else if (name == L"mark-output" && argv.size() == 2) {
            Step step;
            step.kind = StepKind::MarkOutput;
            step.outputBookmark = argv[1];
            action->steps.push_back(std::move(step));
    } else {
        return false;
    }
    return true;
}

}  // namespace kiki::native::playtest::detail
