#pragma once

#include <cstdint>
#include <string>

namespace kiki::native::session_status {

enum class ActiveFrontend { None, Rom, Vpx };

std::wstring formatWallClockAndActiveFrontendOffset(
    unsigned hour, unsigned minute, unsigned second,
    ActiveFrontend activeFrontend, std::uint64_t elapsedSeconds = 0);

}  // namespace kiki::native::session_status
