#pragma once
#include <windows.h>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <sstream>

namespace kiki::native::github_cli {
namespace fs = std::filesystem;
struct Handle {
    HANDLE value;
    ~Handle() { if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value); }
};

inline fs::path githubCli() {
    // Only explicit absolute PATH entries. Never search the current folder.
    const auto *path = _wgetenv(L"PATH");
    if (!path) return {};
    std::wistringstream paths(path);
    for (std::wstring dir; std::getline(paths,dir,L';');) {
        if (dir.size()>1 && dir.front()==L'"' && dir.back()==L'"') dir = dir.substr(1,dir.size()-2);
        fs::path candidate = fs::path(dir)/"gh.exe";
        std::error_code ec;
        if (candidate.is_absolute() && fs::is_regular_file(candidate,ec)) return candidate;
    }
    return {};
}

// The caller supplies only fixed API paths, validated tags or numeric IDs.
// No shell, token argument, interactive prompt or stderr in the downloaded file.
inline bool api(const std::wstring &endpoint, bool binary, const fs::path &file, uint64_t maximum,
                const std::function<bool(uint64_t)> &progress, std::string *memory=nullptr) {
    const auto cli = githubCli();
    if (cli.empty()) return false;
    SECURITY_ATTRIBUTES security{sizeof(SECURITY_ATTRIBUTES),nullptr,TRUE};
    Handle output{CreateFileW(file.c_str(),GENERIC_WRITE | (memory ? GENERIC_READ : 0),
        FILE_SHARE_READ,&security,CREATE_NEW,memory ? FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE
                                                   : FILE_ATTRIBUTE_NORMAL,nullptr)};
    if (output.value == INVALID_HANDLE_VALUE) return false;
    const auto run = [&]() -> bool {
        Handle sink{CreateFileW(L"NUL",GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,
                                &security,OPEN_EXISTING,0,nullptr)};
        if (sink.value == INVALID_HANDLE_VALUE) return false;
        STARTUPINFOW startup{};
        startup.cb = sizeof startup;
        startup.dwFlags = STARTF_USESTDHANDLES;
        startup.hStdOutput = output.value;
        startup.hStdInput = startup.hStdError = sink.value;
        PROCESS_INFORMATION info{};
        auto command = L"\"" + cli.wstring() + L"\" api --hostname github.com " +
                       (binary ? L"-H \"Accept: application/octet-stream\" " : L"") +
                       L"\"repos/" + endpoint + L"\"";
        if (!CreateProcessW(cli.c_str(),command.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW,
                            nullptr,file.parent_path().c_str(),&startup,&info)) return false;
        CloseHandle(info.hThread);
        Handle process{info.hProcess};
        const auto deadline = GetTickCount64()+180000;
        while (WaitForSingleObject(process.value,100)==WAIT_TIMEOUT) {
            LARGE_INTEGER size{};
            if (GetTickCount64()>=deadline || !GetFileSizeEx(output.value,&size) ||
                uint64_t(size.QuadPart)>maximum || (progress && !progress(uint64_t(size.QuadPart)))) {
                TerminateProcess(process.value,1);
                WaitForSingleObject(process.value,5000);
                return false;
            }
        }
        DWORD code{};
        LARGE_INTEGER size{};
        if (!GetExitCodeProcess(process.value,&code) || code!=0 ||
            !GetFileSizeEx(output.value,&size) || size.QuadPart<=0 || uint64_t(size.QuadPart)>maximum) return false;
        if (progress && !progress(uint64_t(size.QuadPart))) return false;
        if (!memory) return true;
        if (size.HighPart || !SetFilePointerEx(output.value,{},nullptr,FILE_BEGIN)) return false;
        std::string body(size.LowPart, '\0');
        DWORD n{};
        if (!ReadFile(output.value,body.data(),size.LowPart,&n,nullptr) || n!=size.LowPart) return false;
        *memory=std::move(body);
        return true;
    };
    const bool ok=run();
    CloseHandle(output.value);
    output.value=INVALID_HANDLE_VALUE;
    if (!ok && !memory) DeleteFileW(file.c_str());
    return ok;
}
} // namespace kiki::native::github_cli
