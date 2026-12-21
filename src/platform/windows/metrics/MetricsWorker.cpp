#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <windows.h>
#include "MetricsHttp.h"
#include "WindowsMetrics.h"
#include "modules/diagnostics/performance/PerformanceWorker.h"
#include "modules/diagnostics/performance/PerformanceService.h"
#include <chrono>
#include <fstream>
#include <filesystem>

namespace kiki::performance {
namespace {
int run(DWORD parentId, const std::wstring &token, const std::filesystem::path &data) {
    HANDLE parent = OpenProcess(SYNCHRONIZE, FALSE, parentId);
    if (!parent) return 2;
    HANDLE stop = OpenEventW(SYNCHRONIZE, FALSE, (L"Local\\KikiMetrics-" + token).c_str());
    if (!stop) { CloseHandle(parent); return 3; }
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa)) { CloseHandle(parent); CloseHandle(stop); return 4; }
    SOCKET listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in address{}; address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    BOOL exclusive = TRUE;
    setsockopt(listener, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<char *>(&exclusive), sizeof(exclusive));
    int result = 0;
    if (bind(listener, reinterpret_cast<sockaddr *>(&address), sizeof(address)) || listen(listener, 8)) result = 5;
    int addressSize = sizeof(address);
    getsockname(listener, reinterpret_cast<sockaddr *>(&address), &addressSize);
    const auto rendezvous = data / "cache" / ("metrics-" + std::string(token.begin(), token.end()) + ".port");
    if (!result) {
        std::error_code ec; std::filesystem::create_directories(rendezvous.parent_path(), ec);
        const auto temporary = rendezvous.wstring() + L".tmp";
        { std::ofstream output{std::filesystem::path(temporary)}; output << ntohs(address.sin_port); if (!output) result = 6; }
        if (!result && !MoveFileExW(temporary.c_str(), rendezvous.c_str(), MOVEFILE_REPLACE_EXISTING)) result = 6;
        DeleteFileW(temporary.c_str());
    }
    if (!result) {
        WindowsMetrics metrics;
        Service service(data / "logs" / "performance");
        std::uint64_t next = 0;
        while (WaitForSingleObject(parent, 0) == WAIT_TIMEOUT && WaitForSingleObject(stop, 0) == WAIT_TIMEOUT) {
            const auto tick = GetTickCount64();
            if (tick >= next) { service.publish(metrics.collect(parentId, GetCurrentProcessId())); next = GetTickCount64() + 1000; }
            const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count();
            if (!service.recording() && now > static_cast<long long>(service.lastRequest() + 12000)) break;
            fd_set readable; FD_ZERO(&readable); FD_SET(listener, &readable);
            timeval wait{0, 100000};
            if (select(0, &readable, nullptr, nullptr, &wait) > 0) {
                SOCKET client = accept(listener, nullptr, nullptr);
                if (client != INVALID_SOCKET) {
                    serveMetricsRequest(client, ntohs(address.sin_port), std::string(token.begin(), token.end()), service);
                    closesocket(client);
                }
            }
        }
    }
    DeleteFileW(rendezvous.c_str());
    closesocket(listener); WSACleanup(); CloseHandle(stop); CloseHandle(parent);
    return result;
}
}
bool workerCommand(const std::vector<std::wstring> &arguments, int *result) {
    if (arguments.size() < 2 || arguments[1] != L"--metrics-worker") return false;
    *result = 2;
    if (arguments.size() != 5 || !validToken(arguments[3])) return true;
    wchar_t *end = nullptr;
    const auto pid = std::wcstoul(arguments[2].c_str(), &end, 10);
    if (!pid || !end || *end || !std::filesystem::path(arguments[4]).is_absolute()) return true;
    try { *result = run(pid, arguments[3], arguments[4]); } catch (...) { *result = 7; }
    return true;
}
} // namespace kiki::performance
