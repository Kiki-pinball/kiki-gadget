#pragma once

#include "modules/updates/installation/FrontendMaintenance.h"
#include "modules/vpx/table_script/TableIntegration.h"
#include "platform/windows/PortableEnvironment.h"

#include <filesystem>
#include <sstream>

namespace kiki::native::vpmu_setup {
namespace fs = std::filesystem;

inline std::wstring unquote(std::wstring value) {
    const auto start = value.find_first_not_of(L" \t");
    if (start == std::wstring::npos) return {};
    value = value.substr(start, value.find_last_not_of(L" \t") - start + 1);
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

// Visual PinMAME's rompath can contain several folders. Reuse an existing
// set wherever it is found, and install a missing one in the first folder.
inline fs::path romPathFolder(const std::wstring &paths, const std::wstring &zip) {
    std::wistringstream input(paths);
    fs::path first;
    std::wstring item;
    while (std::getline(input, item, L';')) {
        const fs::path folder = unquote(item);
        if (!folder.is_absolute()) continue;
        if (first.empty()) first = folder;
        if (regularFile((folder / zip).wstring())) return folder;
    }
    return first;
}

inline fs::path visualPinMameRoms(const std::wstring &zip) {
    const auto setting = [](HKEY root, const wchar_t *key, const wchar_t *name, DWORD view = 0) {
        std::wstring value(32768, L'\0');
        DWORD bytes = static_cast<DWORD>(value.size() * sizeof(wchar_t));
        if (RegGetValueW(root, key, name, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | view,
                         nullptr, value.data(), &bytes) != ERROR_SUCCESS) return std::wstring();
        value.resize(wcslen(value.c_str()));
        return value;
    };
    const auto paths = setting(HKEY_CURRENT_USER, LR"(Software\Freeware\Visual PinMame\globals)", L"rompath");
    if (!paths.empty()) return romPathFolder(paths, zip);
    constexpr auto controller = LR"(CLSID\{F389C8B7-144F-4C63-A2E3-246D168F9D39}\InprocServer32)";
    for (const DWORD view : {RRF_SUBKEY_WOW6464KEY, RRF_SUBKEY_WOW6432KEY}) {
        const fs::path dll = unquote(setting(HKEY_CLASSES_ROOT, controller, nullptr, view));
        if (dll.is_absolute() && regularFile(dll.wstring())) return dll.parent_path() / L"roms";
    }
    return {};
}

// Follow VPMU's lookup order. Creating a local directory would change the
// plugin's choice for every table in that folder.
inline fs::path romFolder(const fs::path &table, const fs::path &player, const std::string &set,
                          const std::wstring &global, const std::wstring &sidecar) {
    if (!table_script::validRomName(set)) return {};
    const auto local = table.parent_path() / L"pinmame" / L"roms";
    if (directoryExists(local.wstring())) return local;
    auto base = unquote(maintenance::readIniValue(sidecar, L"Plugin.VPMU", L"PinMAMEPath"));
    if (base.empty()) base = unquote(maintenance::readIniValue(global, L"Plugin.VPMU", L"PinMAMEPath"));
    if (base.empty()) return visualPinMameRoms(wide(set) + L".zip");
    // Gadget starts VPX in the player's directory.
    const auto folder = player.parent_path() / base / L"roms";
    return folder.is_absolute() ? folder : fs::path{};
}

inline std::wstring romAdvice(const fs::path &folder, const std::string &set) {
    if (!table_script::validRomName(set))
        return L"Check the game's set name in the table script and add it in the VPMU app.";
    const auto zip = wide(set) + L".zip";
    if (folder.empty()) return L"Choose VPMU's ROM folder to install " + zip;
    const auto path = (folder / zip).wstring();
    if (regularFile(path)) return L"Found " + path;
    return L"Install " + zip + L" in " + folder.wstring();
}
} // namespace kiki::native::vpmu_setup
