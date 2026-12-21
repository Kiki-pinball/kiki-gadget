#include "SessionStatus.h"

#include <cwchar>

namespace kiki::native::session_status {

std::wstring formatWallClockAndActiveFrontendOffset(
    unsigned hour, unsigned minute, unsigned second,
    ActiveFrontend activeFrontend, std::uint64_t elapsedSeconds) {
    wchar_t clock[16]{};
    swprintf(clock, sizeof(clock) / sizeof(clock[0]), L"%02u:%02u:%02u",
             hour % 24, minute % 60, second % 60);
    std::wstring text = clock;
    if (activeFrontend == ActiveFrontend::Rom) {
        const std::uint64_t hours = elapsedSeconds / 3600;
        const std::uint64_t minutes = elapsedSeconds / 60 % 60;
        const std::uint64_t seconds = elapsedSeconds % 60;
        wchar_t relative[48]{};
        swprintf(relative, sizeof(relative) / sizeof(relative[0]),
                 L"  \u00B7  ROM +%02llu:%02llu:%02llu",
                 static_cast<unsigned long long>(hours),
                 static_cast<unsigned long long>(minutes),
                 static_cast<unsigned long long>(seconds));
        text += relative;
    } else if (activeFrontend == ActiveFrontend::Vpx) {
        text += L"  \u00B7  VPX";
    }
    return text;
}

}  // namespace kiki::native::session_status
