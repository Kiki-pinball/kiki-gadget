#pragma once
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <pdh.h>
#include "modules/diagnostics/performance/PerformanceModel.h"
#include <map>

namespace kiki::performance {
class Counters {
public:
    Counters();
    ~Counters();
    void collect(Sample &sample);
private:
    PDH_HQUERY query_ = nullptr;
    PDH_HCOUNTER cpu_ = nullptr, gpu_ = nullptr, dedicated_ = nullptr, shared_ = nullptr;
    PDH_HCOUNTER processDedicated_ = nullptr, processShared_ = nullptr;
    std::vector<Gpu> adapters_;
};
std::map<std::wstring, double> counterValues(PDH_HCOUNTER counter);
std::string toUtf8(const std::wstring &text);
bool matchesAdapter(const std::wstring &instance, const std::string &adapter);
} // namespace kiki::performance
