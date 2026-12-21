#pragma once
#include "platform/windows/PortableEnvironment.h"
#include <bcrypt.h>
#include <filesystem>
#include <fstream>

namespace kiki::performance {
struct WorkerClient {
    WorkerClient() = default;
    WorkerClient(const WorkerClient &) = delete;
    WorkerClient &operator=(const WorkerClient &) = delete;
    kiki::native::PortablePaths paths;
    HANDLE process = nullptr, stop = nullptr;
    std::wstring token, rendezvous;
    bool ready = false;
    ULONGLONG started = 0;
    ~WorkerClient() {
        if (stop) SetEvent(stop);
        if (process) { WaitForSingleObject(process, 2000); CloseHandle(process); }
        if (stop) CloseHandle(stop);
        if (!rendezvous.empty()) DeleteFileW(rendezvous.c_str());
    }
    void releaseProcess() {
        if (process) CloseHandle(process);
        if (stop) CloseHandle(stop);
        process = stop = nullptr; ready = false;
        if (!rendezvous.empty()) DeleteFileW(rendezvous.c_str());
    }
    bool start() {
        unsigned char random[16]{};
        if (BCryptGenRandom(nullptr, random, sizeof(random), BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) return false;
        const wchar_t hex[] = L"0123456789abcdef"; token.clear();
        for (auto byte : random) { token += hex[byte >> 4]; token += hex[byte & 15]; }
        stop = CreateEventW(nullptr, TRUE, FALSE, (L"Local\\KikiMetrics-" + token).c_str());
        if (!stop) return false;
        rendezvous = (std::filesystem::path(paths.dataRoot) / "cache" / (L"metrics-" + token + L".port")).wstring();
        // Windows filenames cannot contain quotes; the fixed arguments contain no trailing slash.
        std::wstring command = L"\"" + paths.executable + L"\" --metrics-worker " +
            std::to_wstring(GetCurrentProcessId()) + L" " + token + L" \"" +
            std::filesystem::path(paths.dataRoot).lexically_normal().wstring() + L"\"";
        STARTUPINFOW startup{}; startup.cb = sizeof(startup);
        startup.dwFlags = STARTF_USESHOWWINDOW; startup.wShowWindow = SW_HIDE;
        PROCESS_INFORMATION child{};
        if (!CreateProcessW(paths.executable.c_str(), command.data(), nullptr, nullptr,
                            FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &child)) {
            releaseProcess(); return false;
        }
        process = child.hProcess; CloseHandle(child.hThread);
        started = GetTickCount64(); ready = false; return true;
    }

    std::wstring url() const {
        unsigned port = 0;
        std::ifstream input{std::filesystem::path(rendezvous)};
        input >> port;
        if (!port || port > 65535) return {};
        return L"http://127.0.0.1:" + std::to_wstring(port) + L"/" + token + L"/";
    }
};
} // namespace kiki::performance
