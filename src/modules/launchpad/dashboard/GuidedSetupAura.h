#pragma once

#include <cmath>
#include <cstdint>

namespace kiki::launchpad::dashboard {

inline constexpr int kGuidedSetupAuraRadius = 24;

inline float guidedSetupAuraOpacity(std::uint64_t milliseconds, float distance) {
    if (distance < 0.0f || distance >= kGuidedSetupAuraRadius) return 0.0f;
    const float pulse = 0.5f - 0.5f * std::cos(
        static_cast<float>(milliseconds % 2400) * 6.2831853f / 2400.0f);
    const float falloff = 1.0f - distance / kGuidedSetupAuraRadius;
    return (0.3f + 0.6f * pulse) * falloff * falloff;
}

}  // namespace kiki::launchpad::dashboard
