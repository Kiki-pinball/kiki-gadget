#pragma once
#include "modules/runtime/host/RuntimeStartupStatus.h"
#include "StatusBannerPainting.h"

namespace kiki::native::workspace {

// Paint only the host backbuffer; runtime snapshots and guest pixels are untouched.
inline bool paintStartupBanner(HDC device, const RECT &frame, startup::Banner banner) {
    return paintStatusBanner(device, frame, startup::text(banner));
}

}  // namespace kiki::native::workspace
