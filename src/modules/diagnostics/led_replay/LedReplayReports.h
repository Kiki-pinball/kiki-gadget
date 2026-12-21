#pragma once
#include "LedReplay.h"
namespace kiki::native::led_replay {
std::wstring lampStateReport(const Playback &playback, const std::vector<LampInfo> &inventory);
std::wstring coverageReport(const Comparison &comparison);
}
