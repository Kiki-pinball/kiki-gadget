#pragma once
#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <vector>

namespace kiki::performance {
struct Process {
    std::uint32_t pid = 0, parent = 0, threads = 0;
    std::uint64_t created = 0, cpuTicks = 0, readBytes = 0, writeBytes = 0;
    std::string name, group = "other";
    double cpu = -1, ram = -1, privateRam = -1, commit = -1;
    double dedicated = -1, shared = -1, gpu = -1, readRate = -1, writeRate = -1;
    double handles = -1;
    bool kiki = false;
    bool ioKnown = false;
};
struct Gpu {
    std::string id, name;
    double capacity = 0, sharedCapacity = 0, dedicated = -1, shared = -1, busy = -1;
};
struct Core { std::string id; double cpu = -1; };
struct Sample {
    std::uint64_t timestamp = 0, tick = 0;
    double cpu = -1, ram = -1, totalRam = -1, commit = -1, commitLimit = -1, collectionMs = 0;
    std::vector<Core> cores;
    std::vector<Gpu> gpus;
    std::vector<Process> processes;
};
double utilization(std::uint64_t before, std::uint64_t after,
                   double elapsedMs, unsigned processors);
void deriveProcesses(Sample &sample, const Sample &previous,
                     std::uint32_t gadget, std::uint32_t worker, unsigned processors);
std::string sampleJson(const Sample &sample, bool includeProcesses = true);
std::string quote(const std::string &text);
bool validToken(const std::wstring &token);
} // namespace kiki::performance
