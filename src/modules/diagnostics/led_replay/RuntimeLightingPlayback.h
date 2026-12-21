#pragma once
#include "LedReplay.h"

namespace kiki::native::led_replay {
struct LightingInput {
    std::size_t cursor = 0;
    std::uint64_t ms = 0;
    unsigned slot = 0, command = 0, flags = 0;
    std::uint64_t optionalMask = 0;
    std::vector<std::uint8_t> payload;
};
struct LightingStream {
    std::vector<LightingInput> inputs;
    std::wstring description;
    std::uint64_t endMs = 0;
    std::size_t packetCount = 0;
};
bool lightingStream(const Comparison &, LightingStream *, std::wstring *error,
    std::wstring_view profile = {});
struct RuntimeLightingSample {
    std::uint64_t ms = 0;
    std::size_t cursor = 0;
    std::vector<std::uint8_t> values;
};
struct RuntimeLightingTimeline {
    std::wstring path, error;
    std::string sha256;
    std::vector<RuntimeLightingSample> samples;
    std::vector<bool> available;
    std::vector<std::wstring> unsupportedLamps;
    bool tailLimited = false;
    bool hasLamp(std::size_t index) const { return index < available.size() && available[index]; }
    const RuntimeLightingSample *at(std::uint64_t ms, std::size_t cursor) const;
};
std::wstring lightingPlaybackStatus(const RuntimeLightingTimeline &a, const RuntimeLightingTimeline &b);
using RuntimeLightingPoint = std::pair<std::uint64_t, std::size_t>;
std::vector<RuntimeLightingPoint> lightingDifferences(const RuntimeLightingTimeline &,
    const RuntimeLightingTimeline &);
// Background generation only. No Gadget fade/effect implementation is consulted.
bool renderLightingRuntime(const std::wstring &path, const std::wstring &profile,
    const LightingStream &, const std::vector<LampInfo> &inventory,
    RuntimeLightingTimeline *, const std::function<bool(std::uint64_t)> &progress = {});
}
