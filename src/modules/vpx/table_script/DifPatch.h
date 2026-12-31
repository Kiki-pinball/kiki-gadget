#pragma once

#include "core/Json.h"
#include <windows.h>
#include <atomic>
#include <filesystem>
#include <fstream>

namespace kiki::native::dif_patch {
namespace fs = std::filesystem;

inline bool verified(const std::string &report) {
    // vpxtool verify can exit 0 even when the table is invalid.
    json::Value root;
    if (!json::parse(report, &root) || !root.isArray() || root.array().size() != 1) return false;
    const auto *valid = root.array().front().find("valid");
    return valid && valid->boolean();
}

inline bool run(const fs::path &tool, std::wstring args, const fs::path &log,
                const fs::path &output, const std::atomic<bool> &cancel) {
    if (cancel.load()) return false;
    std::wstring command = L"\"" + tool.wstring() + L"\" " + args;
    SECURITY_ATTRIBUTES security{sizeof(security), nullptr, TRUE};
    const auto file = CreateFileW(log.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &security,
                                  CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdOutput = startup.hStdError = file;
    PROCESS_INFORMATION process{};
    const bool started = CreateProcessW(tool.c_str(), command.data(), nullptr, nullptr, TRUE,
        CREATE_NO_WINDOW, nullptr, tool.parent_path().c_str(), &startup, &process);
    CloseHandle(file);
    if (!started) return false;
    CloseHandle(process.hThread);
    const auto deadline = GetTickCount64() + 180000;
    bool stopped = false;
    while (WaitForSingleObject(process.hProcess, 50) == WAIT_TIMEOUT) {
        std::error_code ec;
        const auto size = fs::file_size(output, ec);
        if (cancel.load() || GetTickCount64() >= deadline || (!ec && size > 4ULL * 1024 * 1024 * 1024)) {
            stopped = true;
            TerminateProcess(process.hProcess, 1);
            WaitForSingleObject(process.hProcess, 2000);
            break;
        }
    }
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hProcess);
    return !stopped && !cancel.load() && code == 0;
}

// The caller supplies the verified bundled executable. Never give the tool an
// existing output path, even if the user cancels or another copy is patching.
inline std::wstring apply(const fs::path &tool, const fs::path &base, const fs::path &patch,
                          const fs::path &target, const std::atomic<bool> &cancel) {
    if (!base.is_absolute() || !patch.is_absolute() || base.parent_path() != target.parent_path() ||
        _wcsicmp(base.extension().c_str(), L".vpx") || _wcsicmp(target.extension().c_str(), L".vpx") ||
        (_wcsicmp(patch.extension().c_str(), L".dif") && _wcsicmp(patch.extension().c_str(), L".diff")) ||
        !fs::is_regular_file(base) || !fs::is_regular_file(patch) || !fs::file_size(patch))
        return L"Choose the original VPX file and a VPURemix DIF patch.";
    if (fs::exists(target)) return L"The patched filename is already in use. No files were replaced.";
    const auto dir = base.parent_path() / (L".kiki-dif-" + std::to_wstring(GetCurrentProcessId()) +
                                          L"-" + std::to_wstring(GetTickCount64()));
    std::error_code ec;
    if (!fs::create_directory(dir, ec)) return L"Could not create a temporary folder beside the table.";
    struct Cleanup {
        fs::path path;
        ~Cleanup() { std::error_code ignored; fs::remove_all(path, ignored); }
    } cleanup{dir};
    const auto staged = dir / L"result.vpx", report = dir / L"verify.json";
    const auto quote = [](const fs::path &path) { return L" \"" + path.wstring() + L"\""; };
    if (!run(tool, L"patch" + quote(base) + quote(patch) + quote(staged), dir / L"patch.log", staged, cancel) ||
        !fs::is_regular_file(staged) || fs::file_size(staged) > 4ULL * 1024 * 1024 * 1024 ||
        !run(tool, L"verify --json" + quote(staged), report, staged, cancel) || fs::file_size(report) > 128 * 1024)
        return cancel.load() ? L"Cancelled" : L"Patch failed. Check the DIF and the exact original VPX version.";
    std::ifstream input(report, std::ios::binary);
    if (!verified(std::string(std::istreambuf_iterator<char>(input), {})))
        return L"The patched table failed verification. Check the original version. No table was replaced.";
    if (cancel.load()) return L"Cancelled";
    if (!MoveFileExW(staged.c_str(), target.c_str(), MOVEFILE_WRITE_THROUGH))
        return L"Could not save the patched copy. Check the folder and filename. No table was replaced.";
    return {};
}
} // namespace kiki::native::dif_patch
