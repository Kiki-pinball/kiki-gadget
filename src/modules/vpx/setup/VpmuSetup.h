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
                                 const std::wstring &sidecar, bool *disabled = nullptr) {
    if (disabled) *disabled = false;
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
                maintenance::readIniBoolean(global, "Plugin.VPMU", "Enable"))) {
            if (disabled) *disabled = true;
            return L"Enable VPMU in VPX plugin settings and check for a table override.";
        }
        return {};
    }
    return L"Gadget could not find the VPMU plugin. Install it for this copy of VPX.";
}


// A shared INI can cover several versions. Keep it intact and carry its
// settings forward when enabling the plugin for just this table.
inline bool enableForTable(fs::path table, const fs::path &active, std::wstring *error) {
    if (_wcsicmp(table.extension().c_str(), L".vpx")) return false;
    const auto ini = table.replace_extension(L".ini");
    if (!_wcsicmp(ini.filename().c_str(), (ini.parent_path().filename().wstring() + L".ini").c_str())) {
        *error = L"This INI is shared by the game folder. Enable VPMU in VPX settings instead.";
        return false;
    }
    if (active.empty() || !_wcsicmp(active.c_str(), ini.c_str()))
        return maintenance::setIniValue(ini.wstring(), L"Plugin.VPMU", L"Enable", L"1", error);
    const fs::path stage = ini.wstring() + L".vpmu-" + std::to_wstring(GetCurrentProcessId());
    if (!CopyFileW(active.c_str(), stage.c_str(), TRUE)) {
        *error = L"Could not copy shared settings for this table.";
        return false;
    }
    if (maintenance::setIniValue(stage.wstring(), L"Plugin.VPMU", L"Enable", L"1", error) &&
        MoveFileExW(stage.c_str(), ini.c_str(), MOVEFILE_WRITE_THROUGH)) return true;
    DeleteFileW(stage.c_str());
    if (error->empty()) *error = L"Could not save settings for this table.";
    return false;
}

inline std::wstring romAdvice(const fs::path &table, const std::string &set,
                              const std::wstring &global, const std::wstring &sidecar) {
    if (!table_script::validRomName(set))
        return L"Check the game's set name in the table script and add it in the VPMU app.";
    const auto zip = wide(set) + L".zip";
    const auto local = table.parent_path() / L"pinmame/roms" / zip;
    if (regularFile(local.wstring())) return L"Found " + local.wstring();
    if (directoryExists(local.parent_path().wstring()))
        return L"This table uses its own ROM folder. Install " + zip + L" in " + local.parent_path().wstring();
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
