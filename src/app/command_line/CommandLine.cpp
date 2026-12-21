#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>

#include "CommandLine.h"

#include <cstdlib>

namespace kiki::native::cli {
namespace {

bool optionValue(const std::vector<std::wstring> &arguments,
                 std::size_t *index, const wchar_t *name,
                 std::wstring *value) {
    const std::wstring prefix = std::wstring(name) + L"=";
    const std::wstring &argument = arguments[*index];
    if (argument.rfind(prefix, 0) == 0) {
        *value = argument.substr(prefix.size());
        return !value->empty();
    }
    if (argument == name && *index + 1 < arguments.size()) {
        *value = arguments[++*index];
        return !value->empty();
    }
    return false;
}

void setError(std::wstring *error, const std::wstring &message) {
    if (error) *error = message;
}

}  // namespace

std::vector<std::wstring> arguments() {
    int count = 0;
    wchar_t **values = CommandLineToArgvW(GetCommandLineW(), &count);
    std::vector<std::wstring> result;
    if (values) {
        result.assign(values, values + count);
        LocalFree(values);
    }
    return result;
}

bool parse(const std::vector<std::wstring> &arguments, Options *options,
           std::wstring *error) {
    if (!options) {
        setError(error, L"Command-line options storage is required.");
        return false;
    }
    for (std::size_t index = 1; index < arguments.size(); ++index) {
        const std::wstring &argument = arguments[index];
        if (argument == L"--help" || argument == L"-h" ||
            argument == L"--build-info") {
            options->help = true;
        } else if (argument == L"--diagnose") {
            options->diagnose = true;
        } else if (argument == L"--run-rom" || argument == L"--unicorn") {
            options->autoStart = true;
        } else if (argument == L"--start-minimized") {
            options->startMinimized = true;
        } else if (argument == L"--headless") {
            options->headless = true;
        } else if (argument == L"--check-edition-update") {
            options->checkEditionUpdate = true;
        } else if (argument == L"--apply-edition-update") {
            options->applyEditionUpdate = true;
        } else if (argument == L"--check-edition-support") {
            options->checkEditionSupport = true;
        } else if (argument == L"--install-edition-support") {
            options->installEditionSupport = true;
        } else if (argument == L"--display-only") {
            options->displayOnly = true;
        } else if (argument == L"--extract") {
            options->extractArguments.assign(arguments.begin() + index + 1,
                                             arguments.end());
            if (options->extractArguments.empty()) {
                setError(error, L"--extract requires a command.");
                return false;
            }
            break;
        } else if (argument == L"--no-video") {
            options->settings.videoDecode = false;
        } else if (optionValue(arguments, &index, L"--apply-update",
                               &options->updateLink)) {
            options->applyUpdate = true;
        } else if (argument.rfind(L"--run-for=", 0) == 0) {
            wchar_t *end = nullptr;
            const unsigned long seconds =
                wcstoul(argument.c_str() + 10, &end, 10);
            if (!end || *end != L'\0' || !seconds || seconds > 86400) {
                setError(error, L"--run-for requires 1..86400 seconds.");
                return false;
            }
            options->runForMilliseconds =
                static_cast<std::uint32_t>(seconds * 1000);
        } else if (optionValue(arguments, &index, L"--check-update",
                               &options->updateLink) ||
                   optionValue(arguments, &index, L"--publisher-key",
                               &options->publisherKeyPath) ||
                   optionValue(arguments, &index, L"--replay-log",
                               &options->replayLogPath) ||
                   optionValue(arguments, &index, L"--game",
                               &options->settings.gamePath) ||
                   optionValue(arguments, &index, L"--sysroot",
                               &options->settings.sysrootPath) ||
                   optionValue(arguments, &index, L"--state",
                               &options->settings.statePath) ||
                   optionValue(arguments, &index, L"--profile",
                               &options->settings.profileId) ||
                   optionValue(arguments, &index, L"--runtime-library",
                               &options->settings.runtimePath) ||
                   optionValue(arguments, &index, L"--openh264",
                               &options->settings.openH264Path)) {
            continue;
        } else {
            setError(error, L"Unknown or incomplete option: " + argument);
            return false;
        }
    }
    if (options->autoStart &&
        (options->settings.gamePath.empty() ||
         options->settings.sysrootPath.empty() ||
         options->settings.statePath.empty() ||
         options->settings.profileId.empty())) {
        setError(
            error,
            L"--run-rom requires --game, --sysroot, --state, and --profile.");
        return false;
    }
    const int editionCommands = int(options->checkEditionUpdate) + int(options->applyEditionUpdate) +
                                int(options->checkEditionSupport) + int(options->installEditionSupport);
    if (editionCommands && (arguments.size() != 2 || editionCommands > 1)) {
        setError(error, L"The edition update and support commands take no other options.");
        return false;
    }
    if (options->headless && options->displayOnly) {
        setError(error, L"--headless cannot be combined with --display-only.");
        return false;
    }
    if ((options->headless || options->displayOnly) && !options->autoStart) {
        setError(error, L"--headless and --display-only require --run-rom.");
        return false;
    }
    return true;
}

}  // namespace kiki::native::cli
