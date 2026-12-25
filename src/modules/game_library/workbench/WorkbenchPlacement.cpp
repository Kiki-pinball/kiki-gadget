#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "WorkbenchDetail.h"
#include "ToolkitPlacement.h"

#include "modules/game_import/relink/Relink.h"
#include "modules/game_library/stern/SternReleaseCatalog.h"
#include "../../../core/SignedUpdateContract.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <tuple>

namespace fs = std::filesystem;

namespace kiki::native::workbench {

using namespace detail;

bool toolkitCollapsed(const PortablePaths &paths) {
    return iniInteger(paths, placementSection(L"global", L"palette"), L"collapsed", 0) == 1;
}

bool saveToolkitCollapsed(const PortablePaths &paths, bool collapsed, std::wstring *error) {
    return writeSectionIni(paths, placementSection(L"global", L"palette"),
                           L"collapsed", collapsed ? L"1" : L"0", error);
}

unsigned loadWindowRotation(const PortablePaths &paths, std::wstring_view scope,
                            std::wstring_view name, unsigned fallback) {
    const int value = iniInteger(paths, placementSection(scope, name), L"rotation", fallback);
    return value >= 0 && value <= 270 && value % 90 == 0 ? unsigned(value) : fallback;
}

bool saveWindowRotation(const PortablePaths &paths, std::wstring_view scope,
                        std::wstring_view name, unsigned degrees, std::wstring *error) {
    if (degrees > 270 || degrees % 90) { setError(error, L"Rotation must be 0, 90, 180 or 270 degrees."); return false; }
    return writeSectionIni(paths, placementSection(scope, name), L"rotation", std::to_wstring(degrees), error);
}

bool addTableDirectory(Settings *settings, const std::wstring &directory) {
    if (!settings || directory.empty()) return false;
    const fs::path normalized = fs::path(directory).lexically_normal();
    const auto existing = std::find_if(
        settings->tableDirectories.begin(), settings->tableDirectories.end(),
        [&](const std::wstring &candidate) {
            return _wcsicmp(fs::path(candidate).lexically_normal().c_str(),
                            normalized.c_str()) == 0;
        });
    if (existing != settings->tableDirectories.end()) return false;
    settings->tableDirectories.push_back(normalized.wstring());
    return true;
}

bool removeTableDirectory(Settings *settings, const std::wstring &directory) {
    if (!settings || directory.empty()) return false;
    const fs::path normalized = fs::path(directory).lexically_normal();
    const auto first = std::remove_if(
        settings->tableDirectories.begin(), settings->tableDirectories.end(),
        [&](const std::wstring &candidate) {
            return _wcsicmp(fs::path(candidate).lexically_normal().c_str(),
                            normalized.c_str()) == 0;
        });
    if (first == settings->tableDirectories.end()) return false;
    settings->tableDirectories.erase(first, settings->tableDirectories.end());
    return true;
}


bool loadWindowPlacement(const PortablePaths &paths,
                         std::wstring_view gameScope,
                         std::wstring_view windowName,
                         WindowPlacement *placement,
                         std::wstring *error) {
    if (!placement) {
        setError(error, L"Window placement destination is missing.");
        return false;
    }
    const std::wstring section = placementSection(gameScope, windowName);
    WindowPlacement loaded;
    loaded.valid = iniInteger(paths, section, L"valid", 0) == 1;
    loaded.x = iniInteger(paths, section, L"x", 0);
    loaded.y = iniInteger(paths, section, L"y", 0);
    loaded.width = iniInteger(paths, section, L"width", 0);
    loaded.height = iniInteger(paths, section, L"height", 0);
    loaded.maximized = iniInteger(paths, section, L"maximized", 0) == 1;
    loaded.alwaysOnTop = iniInteger(paths, section, L"always_on_top", 0) == 1;
    loaded.pinPreferenceExplicit =
        iniInteger(paths, section, L"pin_preference_explicit", 0) == 1;
    if (loaded.valid && (loaded.width < 160 || loaded.height < 120))
        loaded.valid = false;
    *placement = loaded;
    if (error) error->clear();
    return true;
}

bool saveWindowPlacement(const PortablePaths &paths,
                         std::wstring_view gameScope,
                         std::wstring_view windowName,
                         const WindowPlacement &placement,
                         std::wstring *error) {
    const std::wstring section = placementSection(gameScope, windowName);
    const auto writeNumber = [&](const wchar_t *key, int value) {
        // Closing a workspace visits every window. Write only changed keys,
        // using a different fallback so a missing key still gets created.
        if (iniInteger(paths, section, key, value == 0 ? 1 : 0) == value) return true;
        return writeSectionIni(paths, section, key, std::to_wstring(value), error);
    };
    return writeNumber(L"x", placement.x) &&
           writeNumber(L"y", placement.y) &&
           writeNumber(L"width", placement.width) &&
           writeNumber(L"height", placement.height) &&
           writeNumber(L"maximized", placement.maximized ? 1 : 0) &&
           writeNumber(L"always_on_top", placement.alwaysOnTop ? 1 : 0) &&
           writeNumber(L"pin_preference_explicit",
                       placement.pinPreferenceExplicit ? 1 : 0) &&
           writeNumber(L"valid", placement.valid ? 1 : 0);
}


}  // namespace kiki::native::workbench
