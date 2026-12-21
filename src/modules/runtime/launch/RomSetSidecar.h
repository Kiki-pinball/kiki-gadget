#pragma once

#include "../../updates/installation/IniFileDetail.h"

namespace kiki::native::rom_set_selection {

// Rewrite only explicit paths belonging to this exact installation. Saves,
// profile, script choices and every unrelated INI byte remain untouched.
inline bool updateSidecar(const std::wstring &iniPath, const std::wstring &oldRoot,
                          const std::wstring &oldGame, const std::wstring &newSet,
                          std::wstring *error) {
    namespace fs = std::filesystem;
    namespace ini = maintenance::detail;
    std::string before;
    if (!ini::readSmallFile(iniPath, &before, error)) return false;
    std::string after = before;
    for (const auto &[key, expected] : std::vector<std::pair<std::string, std::wstring>>{
             {"Sysroot", oldRoot}, {"Game", oldGame}}) {
        const auto location = ini::locate(after, "Plugin.Kiki", key);
        if (location.rawValue.empty()) continue;
        std::error_code ec;
        const auto configured = (fs::path(iniPath).parent_path() / wide(location.rawValue)).lexically_normal();
        const auto wanted = fs::absolute(expected, ec).lexically_normal();
        if (ec || _wcsicmp(configured.c_str(), wanted.c_str()) != 0) continue;
        ini::spliceSetting(&after, location, "Plugin.Kiki", key + " = " + utf8(newSet) + ini::newlineOf(after), ini::newlineOf(after));
    }
    if (after == before) return true;
    // Keep the exact pre-conversion settings for an explicit rollback.
    const auto backup = iniPath + L".kiki-before-rom-set";
    for (unsigned attempt = 0;; ++attempt) {
        const auto candidate = backup + (attempt ? L"." + std::to_wstring(attempt) : L"");
        if (CopyFileW(iniPath.c_str(), candidate.c_str(), TRUE)) break;
        if (GetLastError() != ERROR_FILE_EXISTS || attempt >= 1000) {
            if (error) *error = L"Cannot preserve the original table settings: " + iniPath;
            return false;
        }
        std::string saved;
        if (ini::readSmallFile(candidate, &saved, nullptr) && saved == before) break;
    }
    return ini::writeReplacement(iniPath, after, error);
}

}  // namespace kiki::native::rom_set_selection
