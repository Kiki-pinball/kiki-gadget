#pragma once

#include "ScenarioCatalog.h"
#include "../../core/Json.h"

#include <cstddef>
#include <functional>
#include <string_view>

namespace kiki::native::playtest::detail {

using json::Value;
using UnsupportedCommand = std::function<void(const std::wstring &)>;

std::wstring fieldString(const Value &value, std::string_view key);
bool matchesProfile(const Scenario &scenario, const std::wstring &profile);
bool readFile(const std::wstring &path, std::string *bytes);
bool parseSteps(const Value *steps, std::vector<Step> *result,
                std::wstring *error);
bool parseStringArray(const Value *array, std::vector<std::wstring> *result,
                      const wchar_t *message, std::wstring *error);
bool parseManifestEvents(const Value *events, std::vector<Command> *commands,
                         std::wstring *error);
bool parseInteger(std::wstring_view text, int minimum, int maximum, int *value);
bool parseIntegerWithBasePrefix(std::wstring_view text, int minimum,
                                int maximum, int *value);
bool parseSeconds(std::wstring_view text, int *milliseconds);
bool parseTimedSwitchPath(const std::wstring &text,
                          std::vector<TimedSwitch> *switches);
bool parseOutputConditions(const std::wstring &text,
                           std::vector<OutputCondition> *conditions);

bool appendBasicCommand(Action *action, const Command &command,
                        const UnsupportedCommand &unsupported);
bool appendOutputCommand(Action *action, const Command &command,
                         std::size_t commandIndex,
                         const UnsupportedCommand &unsupported);
bool appendDisplayCommand(Action *action, const Command &command,
                          const UnsupportedCommand &unsupported);
bool appendDiagnosticCommand(Action *action, const Command &command,
                             const UnsupportedCommand &unsupported);
bool appendChoiceCommand(Action *action, const Command &command,
                         const UnsupportedCommand &unsupported);
bool appendStateCommand(Action *action, const Command &command,
                        const UnsupportedCommand &unsupported);
void appendManifestSteps(Action *action);
Scenario builtInScenario();
bool loadEmbeddedManifest(std::vector<Scenario> *scenarios,
                          std::wstring *error);

}  // namespace kiki::native::playtest::detail
