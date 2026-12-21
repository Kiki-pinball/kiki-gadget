#include "MetricsCounters.h"
#include <pdhmsg.h>
#include <dxgi1_2.h>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace kiki::performance {
bool matchesAdapter(const std::wstring &instance, const std::string &adapter) {
    auto name = toUtf8(instance);
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return std::tolower(c); });
    return name.find(adapter) != name.npos;
}
std::string toUtf8(const std::wstring &text) {
    if (text.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0, nullptr, nullptr);
    std::string value(size, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), value.data(), size, nullptr, nullptr);
    return value;
}
std::map<std::wstring, double> counterValues(PDH_HCOUNTER counter) {
    std::map<std::wstring, double> values;
    if (!counter) return values;
    DWORD bytes = 0, count = 0;
    if (PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100,
            &bytes, &count, nullptr) != static_cast<PDH_STATUS>(PDH_MORE_DATA) || bytes > 16 * 1024 * 1024) return values;
    std::vector<unsigned char> buffer(bytes);
    auto *items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W *>(buffer.data());
    if (PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100,
            &bytes, &count, items) != ERROR_SUCCESS) return values;
    for (DWORD i = 0; i < count; ++i)
        if ((items[i].FmtValue.CStatus == PDH_CSTATUS_VALID_DATA ||
             items[i].FmtValue.CStatus == PDH_CSTATUS_NEW_DATA) &&
            std::isfinite(items[i].FmtValue.doubleValue) && items[i].FmtValue.doubleValue >= 0)
            values[items[i].szName] = items[i].FmtValue.doubleValue;
    return values;
}
Counters::Counters() {
    IDXGIFactory1 *factory = nullptr;
    if (SUCCEEDED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void **>(&factory)))) {
        IDXGIAdapter1 *adapter = nullptr;
        for (UINT i = 0; factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i) {
            if (!adapter) break;
            DXGI_ADAPTER_DESC1 desc{};
            if (SUCCEEDED(adapter->GetDesc1(&desc)) && !(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
                char id[64]{};
                std::snprintf(id, sizeof(id), "luid_0x%08lx_0x%08lx",
                    static_cast<unsigned long>(desc.AdapterLuid.HighPart),
                    static_cast<unsigned long>(desc.AdapterLuid.LowPart));
                Gpu gpu; gpu.id = id; gpu.name = toUtf8(desc.Description);
                gpu.capacity = double(desc.DedicatedVideoMemory);
                gpu.sharedCapacity = double(desc.SharedSystemMemory);
                adapters_.push_back(gpu);
            }
            adapter->Release(); adapter = nullptr;
        }
        factory->Release();
    }
    if (PdhOpenQueryW(nullptr, 0, &query_) != ERROR_SUCCESS) return;
    const auto add = [this](const wchar_t *path, PDH_HCOUNTER *out) {
        if (PdhAddEnglishCounterW(query_, path, 0, out) != ERROR_SUCCESS) *out = nullptr;
    };
    add(L"\\Processor Information(*)\\% Processor Time", &cpu_);
    add(L"\\GPU Engine(*)\\Utilization Percentage", &gpu_);
    add(L"\\GPU Adapter Memory(*)\\Dedicated Usage", &dedicated_);
    add(L"\\GPU Adapter Memory(*)\\Shared Usage", &shared_);
    add(L"\\GPU Process Memory(*)\\Dedicated Usage", &processDedicated_);
    add(L"\\GPU Process Memory(*)\\Shared Usage", &processShared_);
    PdhCollectQueryData(query_);
}
Counters::~Counters() { if (query_) PdhCloseQuery(query_); }
void Counters::collect(Sample &sample) {
    sample.gpus = adapters_;
    if (!query_ || PdhCollectQueryData(query_) != ERROR_SUCCESS) return;
    for (const auto &[name, value] : counterValues(cpu_)) {
        if (name == L"_Total") sample.cpu = std::clamp(value, 0.0, 100.0);
        else if (name.find(L"_Total") == name.npos)
            sample.cores.push_back({toUtf8(name), std::clamp(value, 0.0, 100.0)});
    }
    const auto dedicated = counterValues(dedicated_), shared = counterValues(shared_);
    const auto engines = counterValues(gpu_);
    for (auto &g : sample.gpus) {
        const auto sum = [&g](const auto &values) {
            double result = -1;
            for (const auto &[name, value] : values)
                if (matchesAdapter(name, g.id)) {
                    if (result < 0) result = 0;
                    result += value;
                }
            return result;
        };
        g.dedicated = sum(dedicated); g.shared = sum(shared);
        std::map<std::wstring, double> perEngine;
        for (const auto &[name, value] : engines) {
            const auto luid = name.find(L"luid_");
            if (luid != name.npos && matchesAdapter(name, g.id))
                perEngine[name.substr(luid)] += value;
        }
        for (const auto &[name, value] : perEngine) g.busy = std::max(g.busy, std::min(100.0, value));
    }
    const auto processDedicated = counterValues(processDedicated_), processShared = counterValues(processShared_);
    std::map<DWORD, Process *> processes;
    for (auto &p : sample.processes) {
        processes[p.pid] = &p;
        if (!processDedicated.empty()) p.dedicated = 0;
        if (!processShared.empty()) p.shared = 0;
    }
    const auto apply = [&processes](const auto &values, double Process::*field) {
        for (const auto &[name, value] : values) {
            unsigned long pid = 0;
            if (std::swscanf(name.c_str(), L"pid_%lu_", &pid) != 1) continue;
            const auto it = processes.find(pid);
            if (it == processes.end()) continue;
            auto &target = it->second->*field;
            if (target < 0) target = 0;
            target += value;
        }
    };
    apply(processDedicated, &Process::dedicated); apply(processShared, &Process::shared);
    std::map<DWORD, std::map<std::wstring, double>> busy;
    for (const auto &[name, value] : engines) {
        unsigned long pid = 0;
        const auto luid = name.find(L"luid_");
        if (std::swscanf(name.c_str(), L"pid_%lu_", &pid) == 1 && luid != name.npos)
            busy[pid][name.substr(luid)] += value;
    }
    for (auto &p : sample.processes) {
        if (!engines.empty()) p.gpu = 0;
        for (const auto &[name, value] : busy[p.pid]) p.gpu = std::max(p.gpu, std::min(100.0, value));
    }
}
} // namespace kiki::performance
