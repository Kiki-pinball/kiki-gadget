#pragma once

#include <windows.h>
#include <string>
#include <vector>

namespace kiki::gadget_app {

// Command-line handling owned by one executable. It runs after COM and the
// common controls start and before any shared command or instance claim.
// Returns true when it handled the arguments and set the exit code.
using EditionCommand = bool (*)(const std::vector<std::wstring> &arguments, int &exitCode);

// Shared startup, event handling and shutdown of every Full executable.
int runApplication(HINSTANCE instance, int showCommand, EditionCommand command);

}  // namespace kiki::gadget_app
