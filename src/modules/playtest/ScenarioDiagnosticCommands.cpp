#include "ScenarioCatalogDetail.h"

#include "../runtime/checkpoints/CheckpointName.h"

#include <algorithm>

namespace kiki::native::playtest::detail {

bool appendDiagnosticCommand(Action *action, const Command &command,
                        const UnsupportedCommand &unsupported) {
    const auto &argv = command.argv;
    const std::wstring &name = argv.front();
    if (name == L"wait-device-count" &&
                   (argv.size() == 3 || argv.size() == 4)) {
            int deviceIndex = 0;
            int expectedCount = 0;
            int timeout = 10000;
            if (!parseInteger(argv[1], 0, 65535, &deviceIndex) ||
                !parseInteger(argv[2], 0, 65535, &expectedCount) ||
                (argv.size() == 4 &&
                 !parseSeconds(argv[3], &timeout))) {
                unsupported(name);
                return true;
            }
            Step step;
            step.kind = StepKind::WaitDeviceCount;
            step.deviceIndex = static_cast<std::uint32_t>(deviceIndex);
            step.expectedDeviceCount =
                static_cast<std::uint32_t>(expectedCount);
            step.timeoutMs = timeout;
            action->steps.push_back(std::move(step));
        } else if (name == L"wait-start-phase" &&
                   (argv.size() == 2 || argv.size() == 3)) {
            int phase = 0;
            int timeout = 10000;
            if (!parseIntegerWithBasePrefix(argv[1], 0, 65535, &phase) ||
                (argv.size() == 3 &&
                 !parseSeconds(argv[2], &timeout))) {
                unsupported(name);
                return true;
            }
            Step step;
            step.kind = StepKind::WaitStartPhase;
            step.expectedStartPhase = static_cast<std::uint32_t>(phase);
            step.timeoutMs = timeout;
            action->steps.push_back(std::move(step));
        } else if (name == L"start-diagnostics" && argv.size() == 1) {
            Step step;
            step.kind = StepKind::InspectStartDiagnostics;
            action->steps.push_back(std::move(step));
    } else {
        return false;
    }
    return true;
}

}  // namespace kiki::native::playtest::detail
