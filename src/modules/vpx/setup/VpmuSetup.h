#pragma once

#include "modules/updates/installation/FrontendMaintenance.h"
#include "modules/vpx/table_script/TableIntegration.h"
#include "platform/windows/PortableEnvironment.h"

#include <filesystem>

namespace kiki::native::vpmu_setup {
namespace fs = std::filesystem;

inline std::wstring unquote(std::wstring value) {
    if (value.size() >= 2 && value.front() == L'"' && value.back() == L'"')
        return value.substr(1, value.size() - 2);
    return value;
}

// VPX prefers its program plugin over the per-user installation. Inspect
// configuration only, without loading any DLL or changing VPX settings.
inline std::wstring pluginAdvice(const fs::path &player, const std::wstring &global,
                                 const std::wstring &sidecar) {
    if (player.empty()) return L"Select the Visual Pinball executable in Setup.";
    for (const auto &root : {player.parent_path(), fs::path(global).parent_path()}) {
        if (root.empty()) continue;
        const auto plugin = root / L"plugins/vpmu";
        const auto cfg = (plugin / L"plugin.cfg").wstring();
        if (!regularFile(cfg)) continue;
        const fs::path dll = unquote(maintenance::readIniValue(cfg, L"libraries", L"windows.x64"));
        if (dll.empty() || dll != dll.filename() || !regularFile((plugin / dll).wstring()) ||
            !regularFile((plugin / L"vpmu64.dll").wstring()))
            return L"Check the VPMU installation in " + plugin.wstring();
        if (!maintenance::readIniBoolean(sidecar, "Plugin.VPMU", "Enable",
                maintenance::readIniBoolean(global, "Plugin.VPMU", "Enable")))
            return L"Enable VPMU in VPX plugin settings and check for a table override.";
        return {};
    }
    return L"Gadget could not find the VPMU plugin. Install it for this copy of VPX.";
}

inline std::wstring romAdvice(const fs::path &table, const std::string &set,
                              const std::wstring &global, const std::wstring &sidecar) {
    if (!table_script::validRomName(set))
        return L"Check the game's set name in the table script and add it in the VPMU app.";
    const auto zip = wide(set) + L".zip";
    const auto local = table.parent_path() / L"pinmame/roms" / zip;
    if (regularFile(local.wstring())) return L"Found " + local.wstring();
    auto base = maintenance::readIniValue(sidecar, L"Plugin.VPMU", L"PinMAMEPath");
    if (base.empty()) base = maintenance::readIniValue(global, L"Plugin.VPMU", L"PinMAMEPath");
    if (!base.empty()) {
        const auto shared = fs::path(unquote(base)) / L"roms" / zip;
        if (shared.is_absolute() && regularFile(shared.wstring())) return L"Found " + shared.wstring();
    }
    return L"Use " + zip + L" in VPMU's ROM folder or place it beside the table in pinmame\\roms. "
           L"The VPMU app can prepare the set from your game files.";
}
} // namespace kiki::native::vpmu_setup
