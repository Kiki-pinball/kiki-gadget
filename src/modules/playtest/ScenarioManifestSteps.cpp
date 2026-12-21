#include "ScenarioCatalogDetail.h"

#include <algorithm>

namespace kiki::native::playtest::detail {

void appendManifestSteps(Action *action) {
    if (!action) return;
    const UnsupportedCommand unsupported = [&](const std::wstring &name) {
        if (std::find(action->unsupportedCommands.begin(),
                      action->unsupportedCommands.end(), name) ==
            action->unsupportedCommands.end())
            action->unsupportedCommands.push_back(name);
    };
    std::size_t commandIndex = 0;
    for (const Command &command : action->commands) {
        const auto firstStep = action->steps.size();
        if (command.control) {
            action->steps.push_back(*command.control);
            action->steps.back().eventIndex = command.eventIndex;
            ++commandIndex;
            continue;
        }
        const bool handled =
            appendBasicCommand(action, command, unsupported) ||
            appendOutputCommand(action, command, commandIndex, unsupported) ||
            appendDisplayCommand(action, command, unsupported) ||
            appendDiagnosticCommand(action, command, unsupported) ||
            appendChoiceCommand(action, command, unsupported) ||
            appendStateCommand(action, command, unsupported);
        if (!handled) unsupported(command.argv.front());
        for (auto index = firstStep; index < action->steps.size(); ++index) {
            action->steps[index].eventIndex = command.eventIndex;
            action->steps[index].retainOnFailure = command.retainOnFailure;
        }
        ++commandIndex;
    }
    if (!action->unsupportedCommands.empty()) action->steps.clear();
}

}  // namespace kiki::native::playtest::detail
