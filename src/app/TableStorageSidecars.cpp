#include "TableStorageSidecars.h"
#include "modules/game_library/discovery/GameDiscoveryFilesystem.h"
#include "modules/game_library/onboarding/LibraryOnboarding.h"
#include "modules/updates/installation/FrontendMaintenance.h"
#include "modules/updates/installation/IniFileDetail.h"
#include "modules/vpx/companion_files/CompanionFiles.h"
#include <set>

namespace fs = std::filesystem;
namespace kiki::gadget_app {
namespace {
namespace ini = native::maintenance::detail;
const wchar_t *keyFor(const wchar_t *kind) {
    return std::wstring_view(kind) == L"images" ? L"ImagesPath" : L"StatesPath";
}
}
bool storageSidecars(const fs::path &table, const wchar_t *kind,
                     std::vector<std::wstring> *sidecars, std::wstring *error) {
    const auto local = table / L"kiki" / kind;
    const auto physical = native::library_onboarding::plannedStorageDirectory(table.wstring(), kind, {});
    std::set<fs::path> unique;
    for (const auto &file : native::game_discovery_detail::tableFiles(table.wstring())) {
        auto iniPath = native::companion_files::existing(file, native::companion_files::Kind::Ini);
        if (!iniPath.empty()) unique.insert(std::move(iniPath));
    }
    if (native::directoryExists((table / L"kiki" / L"root").wstring())) {
        *error = L"This table has a legacy kiki\\root. Its ROM and save folders must be converted to the versioned layout before moving them.";
        return false;
    }
    for (const auto &file : unique) {
        std::string bytes;
        if (!ini::readSmallFile(file.wstring(), &bytes, error)) return false;
        const auto setting = ini::locate(bytes, "Plugin.Kiki", native::utf8(keyFor(kind))).rawValue;
        if (!setting.empty()) {
            const auto configured = table / native::wide(setting);
            std::error_code ec;
            if (!native::companion_files::samePath(configured, local) &&
                !native::companion_files::samePath(configured, physical) &&
                !fs::equivalent(configured, local, ec)) {
                *error = file.wstring() + L" already sets " + keyFor(kind) + L" to " +
                    configured.wstring() + L". This table has its own storage location.";
                return false;
            }
        }
        sidecars->push_back(file.wstring());
    }
    return true;
}
bool writeStorageSidecars(const std::vector<std::wstring> &sidecars, const wchar_t *kind,
                          const std::wstring &path, std::wstring *error) {
    for (const auto &file : sidecars)
        if (!native::maintenance::setIniValue(file, L"Plugin.Kiki", keyFor(kind), path, error))
            return false;
    return true;
}
void applyStorageToStarter(const fs::path &table, std::string *bytes) {
    for (const auto kind : {L"images", L"states"}) {
        const auto local = table / L"kiki" / kind;
        const auto physical = native::library_onboarding::plannedStorageDirectory(table.wstring(), kind, {});
        if (native::companion_files::samePath(local, physical)) continue;
        const auto key = native::utf8(keyFor(kind));
        const auto location = ini::locate(*bytes, "Plugin.Kiki", key);
        ini::spliceSetting(bytes, location, "Plugin.Kiki", key + " = " + native::utf8(physical), ini::newlineOf(*bytes));
    }
}
}
