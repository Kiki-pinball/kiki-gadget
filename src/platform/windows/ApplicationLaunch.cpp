#define NOMINMAX
#include "ApplicationLaunch.h"
#include <filesystem>
#include <windows.h>
#include <shellapi.h>

namespace kiki::native::application_launch {

std::wstring quoteArgument(const std::wstring &argument) {
    std::wstring result = L"\"";
    unsigned slashes = 0;
    for (const auto c : argument) {
        if (c == L'\\') { ++slashes; continue; }
        result.append(c == L'"' ? slashes * 2 + 1 : slashes, L'\\');
        slashes = 0;
        result += c;
    }
    result.append(slashes * 2, L'\\');
    return result + L"\"";
}
bool launch(const std::wstring &executable, const std::vector<std::wstring> &arguments, std::wstring *error) {
    std::wstring command = quoteArgument(executable);
    for (std::size_t i = 1; i < arguments.size(); ++i) command += L" " + quoteArgument(arguments[i]);
    STARTUPINFOW startup{}; startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    const auto directory = std::filesystem::path(executable).parent_path().wstring();
    if (!CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, FALSE, 0,
                        nullptr, directory.c_str(), &startup, &process)) {
        if (error) *error = L"Could not open " + executable + L" (Windows error " + std::to_wstring(GetLastError()) + L").";
        return false;
    }
    CloseHandle(process.hThread); CloseHandle(process.hProcess);
    return true;
}

bool launchElevated(const std::wstring &executable, std::wstring *error) {
    if (error) error->clear();
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOASYNC;
    info.lpVerb = L"runas";
    info.lpFile = executable.c_str();
    const auto directory = std::filesystem::path(executable).parent_path().wstring();
    info.lpDirectory = directory.c_str();
    info.nShow = SW_SHOWNORMAL;
    if (ShellExecuteExW(&info)) return true;
    const DWORD code = GetLastError();
    if (code != ERROR_CANCELLED && error)
        *error = L"Could not open " + executable + L" as administrator (Windows error " +
                 std::to_wstring(code) + L").";
    return false;
}
}  // namespace kiki::native::application_launch
