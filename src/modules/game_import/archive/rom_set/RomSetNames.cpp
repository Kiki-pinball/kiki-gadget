#include "RomSet.h"

#include <kiki/kiki_game_formats.h>
#include <cwctype>

namespace kiki::native::rom_set {
using kiki::spike2::allDigits;

std::string spike2ProfileGame(const std::string &directory, const std::string &gameId) {
    for (const auto &title : kiki::spike2::kTitleStems)
        if (directory == title.gameDirectory)
            return title.profileGame ? title.profileGame : title.gameDirectory;
    return gameId;
}

bool setNameForGame(const std::string &gameDirectory,
                    const std::string &version, std::string *set) {
    return kiki::spike2::setNameForGame(gameDirectory, version, set);
}

bool installationName(const std::string &gameDirectory, const std::string &profileGame,
                      const std::string &version, std::string *set) {
    if (setNameForGame(gameDirectory, version, set)) return true;
    const auto first = version.find('.');
    const auto last = version.rfind('.');
    if (!set || profileGame.empty() || profileGame.find_first_not_of(
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") != std::string::npos ||
        first == last || !allDigits(version.substr(0, first)) ||
        !allDigits(version.substr(first + 1, last - first - 1)) ||
        !allDigits(version.substr(last + 1))) return false;
    *set = profileGame + "-" + version;
    for (auto &c : *set) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    return true;
}

bool parseSetName(const std::string &set, SetName *name) {
    kiki::spike2::SetName found;
    if (!name || !kiki::spike2::parseSetName(set, &found) ||
        found.set != kiki::spike2::lower(set)) return false;
    *name = {found.set, found.gameDirectory, found.version, found.profileGame};
    return true;
}

static bool parsePath(const std::wstring &path, SetName *name, bool editions) {
    // Avoid a locale-dependent wide filesystem conversion on POSIX.
    const auto slash = path.find_last_of(L"/\\");
    const auto start = slash == std::wstring::npos ? 0 : slash + 1;
    const auto dot = path.find_last_of(L'.');
    if (dot == std::wstring::npos || dot <= start) return false;
    auto extension = path.substr(dot);
    for (auto &c : extension) c = static_cast<wchar_t>(towlower(c));
    if (extension != L".zip") return false;
    std::string base;
    for (auto i = start; i < dot; ++i)
        base.push_back(path[i] <= 0x7f ? static_cast<char>(path[i]) : '?');
    if (!editions) return parseSetName(base, name);
    kiki::spike2::SetName found;
    if (!name || !kiki::spike2::parseRomName(base, &found)) return false;
    *name = {found.set, found.gameDirectory, found.version, found.profileGame};
    return true;
}

bool setNameForPath(const std::wstring &path, SetName *name) {
    return parsePath(path, name, false);
}

bool recognizeSetPath(const std::wstring &path, SetName *name) {
    return parsePath(path, name, true);
}

}  // namespace kiki::native::rom_set
