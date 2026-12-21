#include "WindowsMetrics.h"
#include "MetricsCounters.h"
#include <tlhelp32.h>
#include <psapi.h>
#include <chrono>
#include <algorithm>

namespace kiki::performance {
namespace {
std::uint64_t ticks(FILETIME t) { return (std::uint64_t(t.dwHighDateTime) << 32) | t.dwLowDateTime; }
bool hasKiki(DWORD pid) {
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snapshot == INVALID_HANDLE_VALUE) return false;
    MODULEENTRY32W entry{}; entry.dwSize = sizeof(entry);
    bool found = false;
    if (Module32FirstW(snapshot, &entry)) do {
        std::wstring name = entry.szModule;
        std::transform(name.begin(), name.end(), name.begin(), ::towlower);
        if (name.find(L"kiki_runtime") != name.npos) { found = true; break; }
    } while (Module32NextW(snapshot, &entry));
    CloseHandle(snapshot); return found;
}
}
struct WindowsMetrics::Impl {
    Counters counters;
    Sample previous;
    struct ModuleCache { std::uint64_t created, checked; bool kiki; };
    std::map<DWORD, ModuleCache> modules;
};
WindowsMetrics::WindowsMetrics() : impl_(std::make_unique<Impl>()) {}
WindowsMetrics::~WindowsMetrics() = default;
Sample WindowsMetrics::collect(std::uint32_t gadget, std::uint32_t worker) {
    Sample s; s.tick = GetTickCount64();
    s.timestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    MEMORYSTATUSEX memory{}; memory.dwLength = sizeof(memory);
    if (GlobalMemoryStatusEx(&memory)) {
        s.totalRam = double(memory.ullTotalPhys);
        s.ram = double(memory.ullTotalPhys - memory.ullAvailPhys);
    }
    PERFORMANCE_INFORMATION info{}; info.cb = sizeof(info);
    if (GetPerformanceInfo(&info, sizeof(info))) {
        s.commit = double(info.CommitTotal) * info.PageSize;
        s.commitLimit = double(info.CommitLimit) * info.PageSize;
    }
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W entry{}; entry.dwSize = sizeof(entry);
    if (snapshot != INVALID_HANDLE_VALUE && Process32FirstW(snapshot, &entry)) do {
        if (!entry.th32ProcessID) continue;
        Process p; p.pid = entry.th32ProcessID; p.parent = entry.th32ParentProcessID;
        p.name = toUtf8(entry.szExeFile); p.threads = entry.cntThreads;
        HANDLE process = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, p.pid);
        if (!process) process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, p.pid);
        if (process) {
            FILETIME created{}, exit{}, kernel{}, user{};
            if (GetProcessTimes(process, &created, &exit, &kernel, &user)) {
                p.created = ticks(created); p.cpuTicks = ticks(kernel) + ticks(user);
            }
            // EX2 is supported on updated Windows 10/11; keep older systems useful.
            struct MemoryEx2 { PROCESS_MEMORY_COUNTERS_EX base; SIZE_T privateWorkingSet; ULONG64 sharedCommit; };
            MemoryEx2 pm{}; pm.base.cb = sizeof(pm);
            if (GetProcessMemoryInfo(process, reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&pm), sizeof(pm)))
                p.privateRam = double(pm.privateWorkingSet);
            else {
                pm = {}; pm.base.cb = sizeof(pm.base);
                GetProcessMemoryInfo(process, reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&pm), sizeof(pm.base));
            }
            if (pm.base.WorkingSetSize) { p.ram = double(pm.base.WorkingSetSize); p.commit = double(pm.base.PrivateUsage); }
            IO_COUNTERS io{};
            if (GetProcessIoCounters(process, &io)) {
                p.readBytes = io.ReadTransferCount; p.writeBytes = io.WriteTransferCount;
                p.readRate = p.writeRate = 0;
                p.ioKnown = true;
            }
            DWORD handles = 0;
            if (GetProcessHandleCount(process, &handles)) p.handles = handles;
            CloseHandle(process);
        }
        s.processes.push_back(p);
    } while (Process32NextW(snapshot, &entry));
    if (snapshot != INVALID_HANDLE_VALUE) CloseHandle(snapshot);
    deriveProcesses(s, impl_->previous, gadget, worker, GetActiveProcessorCount(ALL_PROCESSOR_GROUPS));
    std::map<DWORD, Impl::ModuleCache> modules;
    for (auto &p : s.processes) if (p.pid == gadget || p.group == "vpx") {
        const auto old = impl_->modules.find(p.pid);
        if (old != impl_->modules.end() && old->second.created == p.created &&
            s.tick - old->second.checked < 5000) modules[p.pid] = old->second;
        else modules[p.pid] = {p.created, s.tick, hasKiki(p.pid)};
        p.kiki = modules[p.pid].kiki;
    }
    impl_->modules = std::move(modules);
    impl_->counters.collect(s);
    s.collectionMs = double(GetTickCount64() - s.tick);
    impl_->previous = s;
    return s;
}
} // namespace kiki::performance
