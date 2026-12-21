#include "ScenarioCatalogDetail.h"

#include "../runtime/checkpoints/CheckpointName.h"

#include <algorithm>

namespace kiki::native::playtest::detail {

bool appendDisplayCommand(Action *action, const Command &command,
                        const UnsupportedCommand &unsupported) {
    const auto &argv = command.argv;
    const std::wstring &name = argv.front();
    if ((name == L"mark-display" ||
                    name == L"mark-display-handoff") && argv.size() == 2) {
            Step step;
            step.kind = StepKind::MarkDisplay;
            step.displayBookmark = argv[1];
            action->steps.push_back(std::move(step));
        } else if (name == L"wait-display-since" &&
                   (argv.size() == 3 || argv.size() == 4)) {
            int timeout = 10000;
            if (argv.size() == 4 && !parseSeconds(argv[3], &timeout)) {
                unsupported(name);
                return true;
            }
            Step step;
            step.kind = StepKind::WaitDisplay;
            step.displayBookmark = argv[1];
            step.displayPattern = argv[2];
            step.timeoutMs = timeout;
            action->steps.push_back(std::move(step));
        } else if (name == L"wait-display-text" &&
                   (argv.size() == 2 || argv.size() == 3)) {
            int timeout = 10000;
            if (argv.size() == 3 && !parseSeconds(argv[2], &timeout)) {
                unsupported(name);
                return true;
            }
            Step step;
            step.kind = StepKind::WaitDisplay;
            step.displayPattern = argv[1];
            step.timeoutMs = timeout;
            step.includeLatestDisplay = true;
            action->steps.push_back(std::move(step));
        } else if (name == L"assert-display-text" && argv.size() == 2) {
            Step step;
            step.kind = StepKind::WaitDisplay;
            step.displayPattern = argv[1];
            step.includeLatestDisplay = true;
            action->steps.push_back(std::move(step));
        } else if (name == L"display-text" && argv.size() <= 2) {
            Step step;
            step.kind = StepKind::WaitDisplay;
            step.includeLatestDisplay = true;
            action->steps.push_back(std::move(step));
    } else {
        return false;
    }
    return true;
}

}  // namespace kiki::native::playtest::detail
