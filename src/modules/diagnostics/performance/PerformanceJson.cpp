#include "PerformanceModel.h"
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>

namespace kiki::performance {
namespace {
std::string number(double value) {
    if (!std::isfinite(value) || value < 0) return "null";
    std::ostringstream out; out.imbue(std::locale::classic());
    out << std::fixed << std::setprecision(2) << value; return out.str();
}
void metric(std::ostringstream &out, const char *key, double value) {
    out << "," << quote(key) << ":" << number(value);
}
std::string process(const Process &p) {
    std::ostringstream out;
    out << "{\"pid\":" << p.pid << ",\"created\":" << quote(std::to_string(p.created))
        << ",\"name\":" << quote(p.name) << ",\"group\":" << quote(p.group)
        << ",\"kiki\":" << (p.kiki ? "true" : "false") << ",\"threads\":" << p.threads;
    metric(out, "cpu", p.cpu); metric(out, "ram", p.ram); metric(out, "privateRam", p.privateRam);
    metric(out, "commit", p.commit); metric(out, "dedicated", p.dedicated);
    metric(out, "shared", p.shared); metric(out, "gpu", p.gpu);
    metric(out, "readRate", p.readRate); metric(out, "writeRate", p.writeRate);
    metric(out, "handles", p.handles);
    return out.str() + "}";
}
}
std::string sampleJson(const Sample &s, bool includeProcesses) {
    std::ostringstream out;
    out << "{\"timestamp\":" << s.timestamp << ",\"tick\":" << s.tick;
    metric(out, "cpu", s.cpu); metric(out, "ram", s.ram); metric(out, "totalRam", s.totalRam);
    metric(out, "commit", s.commit); metric(out, "commitLimit", s.commitLimit);
    metric(out, "collectionMs", s.collectionMs);
    out << ",\"cores\":[";
    if (includeProcesses) for (std::size_t i = 0; i < s.cores.size(); ++i) {
        if (i) out << ',';
        out << "{\"id\":" << quote(s.cores[i].id) << ",\"cpu\":" << number(s.cores[i].cpu) << "}";
    }
    out << "],\"gpus\":[";
    for (std::size_t i = 0; i < s.gpus.size(); ++i) {
        if (i) out << ',';
        const auto &g = s.gpus[i];
        out << "{\"id\":" << quote(g.id) << ",\"name\":" << quote(g.name);
        metric(out, "capacity", g.capacity); metric(out, "sharedCapacity", g.sharedCapacity);
        metric(out, "dedicated", g.dedicated); metric(out, "shared", g.shared);
        metric(out, "busy", g.busy); out << "}";
    }
    out << "],\"processes\":[";
    bool first = true;
    for (const auto &p : s.processes) {
        if (!includeProcesses && p.group == "other" && !p.kiki) continue;
        if (!first) out << ',';
        first = false; out << process(p);
    }
    return out.str() + "]}";
}
} // namespace kiki::performance
