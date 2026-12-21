#pragma once

#include <cstdlib>

// Pure arithmetic behind the per-monitor DPI scaling control. It has no
// Windows dependency so the reverse-engineered relative-index rules can be
// unit-tested on their own; DisplayControl.cpp does the actual API calls.
//
// Background: Windows has no documented API to set the "Scale" percentage a
// user picks in Settings > Display. The Settings app talks to the kernel
// through two private DisplayConfigGetDeviceInfo/DisplayConfigSetDeviceInfo
// request types (-3 to read, -4 to write) whose payloads never express an
// absolute percent. They express a *step offset* relative to the scale
// Windows recommends for that monitor, using the fixed ladder of percent
// steps below. The reading also reports how far below and above the
// recommendation that monitor may go, so the absolute floor (always 100%)
// sits at abs(minScaleRel) steps below the recommended one. This mirrors the
// well-known SetDPI utility (imniko/SetDPI) that Gadget replaces.
namespace kiki::native::display {

// Percent ladder Windows exposes, in the order the private API indexes it.
constexpr unsigned kScalePercentSteps[] = {100, 125, 150, 175, 200, 225,
                                           250, 300, 350, 400, 450, 500};
constexpr int kScaleStepCount =
    static_cast<int>(sizeof(kScalePercentSteps) / sizeof(kScalePercentSteps[0]));

// Raw values from the private "get scale" request: every field counts ladder
// steps relative to the OS-recommended scale, so minRel <= 0 <= maxRel and
// curRel lies between them.
struct ScaleSteps {
    int minRel = 0;
    int curRel = 0;
    int maxRel = 0;
};

// Absolute percents derived from one ScaleSteps reading. Zero marks a value
// the ladder could not express (a corrupt or future reading).
struct ScaleRange {
    unsigned recommended = 0;
    unsigned current = 0;
    unsigned minimum = 0;
    unsigned maximum = 0;
};

inline unsigned percentFromRelative(const ScaleSteps &steps, int scaleRel) {
    const int index = std::abs(steps.minRel) + scaleRel;
    if (index < 0 || index >= kScaleStepCount) return 0;
    return kScalePercentSteps[index];
}

inline ScaleRange scaleRangeFromRelative(const ScaleSteps &steps) {
    ScaleRange range;
    range.recommended = percentFromRelative(steps, 0);
    range.current = percentFromRelative(steps, steps.curRel);
    range.minimum = percentFromRelative(steps, steps.minRel);
    range.maximum = percentFromRelative(steps, steps.maxRel);
    return range;
}

inline int scaleStepIndex(unsigned percent) {
    for (int index = 0; index < kScaleStepCount; ++index)
        if (kScalePercentSteps[index] == percent) return index;
    return -1;
}

inline bool supportedScalePercent(unsigned percent) {
    return scaleStepIndex(percent) >= 0;
}

// Windows refuses offsets outside the monitor's reported range, so a request
// past either end is pulled back to the nearest end instead of failing.
inline unsigned clampedScalePercent(const ScaleSteps &steps, unsigned percent) {
    const ScaleRange range = scaleRangeFromRelative(steps);
    if (range.minimum && percent < range.minimum) return range.minimum;
    if (range.maximum && percent > range.maximum) return range.maximum;
    return percent;
}

// Offset to send in the private "set scale" request for the given percent.
// Only ladder values are accepted; unsupported percents are rejected rather
// than rounded so the caller never silently applies a different scale.
inline bool relativeForPercent(const ScaleSteps &steps, unsigned percent,
                               int *scaleRel) {
    const int recommendedIndex = std::abs(steps.minRel);
    if (recommendedIndex >= kScaleStepCount) return false;
    const int target = scaleStepIndex(clampedScalePercent(steps, percent));
    if (target < 0) return false;
    if (scaleRel) *scaleRel = target - recommendedIndex;
    return true;
}

}  // namespace kiki::native::display
