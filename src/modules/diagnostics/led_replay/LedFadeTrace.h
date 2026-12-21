#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace kiki::native::led_replay {
struct FadeCommand {
    std::uint64_t ns = 0, line = 0;
    int opcode = 0, target = 0, count = 0;
    bool invalidates = false;
    std::vector<unsigned> payload;
};
struct FadePoint {
    std::uint64_t ns = 0;
    unsigned raw = 0;
    int modeled = 0;
    bool known = false;
    double firmwarePercent() const { return raw * 100.0 / 32768; }
    double modelPercent() const { return modeled ? (modeled + 1) * 100.0 / 256 : 0; }
};
struct FadeTrace {
    std::string name, description, source;
    int slot = 0, index = 0;
    std::vector<FadeCommand> commands;
    std::vector<FadePoint> points;
    double maximumDifference = 0;
    bool outsideRange = false;
};
struct FadeTraceReport {
    std::string profile, firmwareHash;
    std::vector<FadeTrace> traces;
};
bool parseFadeTrace(std::string_view bytes, FadeTraceReport *report, std::string *error);
}
