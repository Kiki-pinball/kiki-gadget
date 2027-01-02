#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace kiki::native::table_script {

enum class Integration { Unknown, Kiki, Vpx, Vpmu };

inline constexpr bool runsInVpx(Integration integration) {
    return integration == Integration::Vpx || integration == Integration::Vpmu;
}

// Unknown loaders can still run in VPX without a controller choice.
inline constexpr bool launchDirectly(Integration integration) {
    return integration == Integration::Unknown || runsInVpx(integration);
}

// Ignore obsolete controller names so the next inspection can classify the
// table normally. A recorded "unknown" is a valid inspection result.
inline constexpr bool knownDetection(std::wstring_view name) {
    return name == L"kiki" || name == L"vpx" || name == L"vpmu" || name == L"unknown";
}

// Inspect code without executing VBScript. A dynamic Kiki profile still uses
// Kiki; unrelated strings, comments and files beside a table are not evidence.
Integration integrationFromScript(const std::string &script);

enum class RomRequirement { None, Required, Unknown };
struct PinMameRom {
    RomRequirement requirement = RomRequirement::Unknown;
    std::string name;
    /* Every distinct plain literal game-name value seen in the script, in
     * script order. When the single required set cannot be resolved - a
     * Select Case over several romsets, for example - these are offered as
     * manual choices instead of a dead end. */
    std::vector<std::string> candidates;
};
PinMameRom pinMameRomFromScript(const std::string &script);
bool validRomName(const std::string &name);
const wchar_t *integrationLabel(Integration integration, RomRequirement requirement);

inline bool showIntegrationBadges(const std::vector<Integration> &integrations) {
    for (const auto integration : integrations)
        if (runsInVpx(integration)) return true;
    return false;
}

} // namespace kiki::native::table_script
