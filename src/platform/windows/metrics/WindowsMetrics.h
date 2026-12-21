#pragma once
#include "modules/diagnostics/performance/PerformanceModel.h"
#include <memory>

namespace kiki::performance {
class WindowsMetrics {
public:
    WindowsMetrics();
    ~WindowsMetrics();
    Sample collect(std::uint32_t gadget, std::uint32_t worker);
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace kiki::performance
