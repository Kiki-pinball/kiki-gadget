#pragma once

#include "modules/runtime/host/PlatformTypes.h"
#include <kiki/kiki_runtime.h>

// Card and platform descriptors for this build. Each build selects one copy
// of this header through KIKI_GADGET_PLATFORM_DIR.
namespace kiki::native::card {
inline constexpr CardFormat additional{};
inline constexpr bool hasReader = false;
inline constexpr std::string_view additionalPlayfield(std::string_view) { return {}; }
}  // namespace kiki::native::card

namespace kiki::native::linked {
inline constexpr Platform platforms[] = {
    {KIKI_RUNTIME_PLATFORM_SPIKE2_ARMHF, "spike2", L"dynarmic"},
};
}  // namespace kiki::native::linked
