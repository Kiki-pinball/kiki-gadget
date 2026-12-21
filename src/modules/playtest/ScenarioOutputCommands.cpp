#include "ScenarioCatalogDetail.h"

#include "../runtime/checkpoints/CheckpointName.h"

#include <algorithm>

namespace kiki::native::playtest::detail {

bool appendOutputCommand(Action *action, const Command &command,
                         std::size_t commandIndex,
                         const UnsupportedCommand &unsupported) {
    const auto &argv = command.argv;
    const std::wstring &name = argv.front();
    if ((name == L"wait-output" &&
                    (argv.size() == 4 || argv.size() == 5)) ||
                   (name == L"wait-output-since" &&
                    (argv.size() == 5 || argv.size() == 6))) {
            const bool bookmarked = name == L"wait-output-since";
            const std::size_t offset = bookmarked ? 1u : 0u;
            int timeout = 10000;
            if (argv.size() == (bookmarked ? 6u : 5u) &&
                !parseSeconds(argv.back(), &timeout)) {
                unsupported(name);
                return true;
            }
            Step step;
            step.kind = StepKind::WaitOutput;
            step.outputBookmark = bookmarked ? argv[1] : std::wstring();
            step.outputKind = argv[1 + offset];
            step.outputIdentity = argv[2 + offset];
            step.expectedOutputValue = argv[3 + offset];
            step.timeoutMs = timeout;
            action->steps.push_back(std::move(step));
        } else if (name == L"pulse-wait-output" &&
                   (argv.size() == 5 || argv.size() == 6 ||
                    argv.size() == 7)) {
            int hold = 120;
            int timeout = 10000;
            if ((argv.size() >= 6 &&
                 !parseInteger(argv[5], 20, 10000, &hold)) ||
                (argv.size() == 7 &&
                 !parseSeconds(argv[6], &timeout))) {
                unsupported(name);
                return true;
            }
            const std::wstring bookmark = L"__pulse_" +
                std::to_wstring(commandIndex);
            Step mark;
            mark.kind = StepKind::MarkOutput;
            mark.outputBookmark = bookmark;
            action->steps.push_back(std::move(mark));
            action->steps.push_back(
                {StepKind::Pulse, argv[1], hold, 0, false, {}});
            Step wait;
            wait.kind = StepKind::WaitOutput;
            wait.outputBookmark = bookmark;
            wait.outputKind = argv[2];
            wait.outputIdentity = argv[3];
            wait.expectedOutputValue = argv[4];
            wait.timeoutMs = timeout;
            action->steps.push_back(std::move(wait));
    } else {
        return false;
    }
    return true;
}

}  // namespace kiki::native::playtest::detail
