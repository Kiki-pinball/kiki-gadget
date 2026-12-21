#include "PerformanceModel.h"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <set>
#include <cctype>

namespace kiki::performance {
double utilization(std::uint64_t before, std::uint64_t after,
                   double elapsedMs, unsigned processors) {
    if (after < before || elapsedMs <= 0 || !processors) return -1;
    return std::clamp((after - before) / (elapsedMs * 100.0 * processors), 0.0, 100.0);
}
bool validToken(const std::wstring &token) {
    return token.size() == 32 && std::all_of(token.begin(), token.end(),
        [](wchar_t c) { return (c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'f'); });
}
void deriveProcesses(Sample &sample, const Sample &previous,
                     std::uint32_t gadget, std::uint32_t worker, unsigned processors) {
    std::map<std::uint32_t, const Process *> old, current;
    for (const auto &p : previous.processes) old[p.pid] = &p;
    for (const auto &p : sample.processes) current[p.pid] = &p;
    const double elapsed = sample.tick > previous.tick ? double(sample.tick - previous.tick) : 0;
    for (auto &p : sample.processes) {
        const auto it = old.find(p.pid);
        if (it != old.end() && p.created && p.created == it->second->created && elapsed > 0) {
            p.cpu = utilization(it->second->cpuTicks, p.cpuTicks, elapsed, processors);
            if (p.ioKnown && it->second->ioKnown && p.readBytes >= it->second->readBytes)
                p.readRate = (p.readBytes - it->second->readBytes) * 1000.0 / elapsed;
            else p.readRate = -1;
            if (p.ioKnown && it->second->ioKnown && p.writeBytes >= it->second->writeBytes)
                p.writeRate = (p.writeBytes - it->second->writeBytes) * 1000.0 / elapsed;
            else p.writeRate = -1;
        } else { p.readRate = p.writeRate = -1; }
        if (p.pid == worker) { p.group = "monitor"; continue; }
        if (p.pid == gadget) { p.group = "gadget"; continue; }
        std::string name = p.name;
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return std::tolower(c); });
        if (name.rfind("vpinball", 0) == 0 && name.find(".exe") != name.npos) {
            p.group = "vpx"; continue;
        }
        if (name != "msedgewebview2.exe") continue;
        const auto *child = &p;
        std::set<std::uint32_t> visited;
        while (visited.insert(child->pid).second) {
            const auto parent = current.find(child->parent);
            if (parent == current.end() || !child->created || !parent->second->created ||
                parent->second->created > child->created) break;
            if (parent->first == gadget) { p.group = "gadget"; break; }
            child = parent->second;
        }
    }
}
std::string quote(const std::string &text) {
    std::ostringstream out;
    out << '"';
    for (unsigned char c : text) {
        if (c == '"' || c == '\\') out << '\\' << c;
        else if (c < 32) out << "\\u" << std::hex << std::setw(4) << std::setfill('0') << unsigned(c);
        else out << c;
    }
    return out.str() + '"';
}
} // namespace kiki::performance
