#include "WindowsMetrics.h"
#include "MetricsCounters.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <iostream>
#include <algorithm>
#include <fstream>
#include "modules/diagnostics/performance/PerformanceModel.h"

int main(int argc, char **argv) {
    if (!kiki::performance::matchesAdapter(L"luid_0x00000000_0x014B6CAA_phys_0", "luid_0x00000000_0x014b6caa") ||
        kiki::performance::matchesAdapter(L"luid_0x00000000_0x014B6CAA_phys_0", "luid_0x00000000_0x000117c2"))
        return 1;
    kiki::performance::WindowsMetrics metrics;
    metrics.collect(GetCurrentProcessId(), 0);
    Sleep(1100);
    const auto sample = metrics.collect(GetCurrentProcessId(), 0);
    const auto own = std::find_if(sample.processes.begin(), sample.processes.end(),
        [](const auto &p) { return p.pid == GetCurrentProcessId(); });
    if (sample.totalRam <= 0 || sample.ram < 0 || sample.ram > sample.totalRam ||
        own == sample.processes.end() || own->ram <= 0 || own->cpu < 0 || own->group != "gadget") {
        std::cerr << "Live Windows memory/process sampling failed\n"; return 1;
    }
    if (argc > 1) { std::ofstream out(argv[1]); out << kiki::performance::sampleJson(sample); }
    std::cout << "Processes: " << sample.processes.size() << ", logical processors: " << sample.cores.size()
              << ", GPUs: " << sample.gpus.size() << ", collection ms: " << sample.collectionMs << '\n';
    return 0;
}
