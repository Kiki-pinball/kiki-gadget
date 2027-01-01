#include "RomSet.h"

#include <kiki/kiki_game_formats.h>
#include <cwctype>

namespace kiki::native::rom_set {

const std::vector<std::string> &spike2ProfileIds() {
    static const auto ids = [] {
        struct Pair { std::string_view system; const char *id; };
        static constexpr Pair profiles[] = {
#include <kiki_profile_pairs.inc>
        };
        std::vector<std::string> result;
        for (const auto &p : profiles)
            if (p.system == "spike2") result.emplace_back(p.id);
        return result;
    }();
    return ids;
}

std::string spike2ProfileGame(const std::string &directory, const std::string &gameId) {
    const auto *machine = kiki::spike2::machineFor(directory);
    return machine ? machine->game : gameId;
}

bool installationName(const std::string &gameDirectory, const std::string &profileGame,
                      const std::string &version, std::string *set) {
    const auto game = spike2ProfileGame(gameDirectory, profileGame);
    if (!set || game.empty() || game.find_first_not_of(
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") != std::string::npos ||
        !kiki::spike2::validVersion(version)) return false;
    *set = kiki::spike2::lower(game) + "-" + version;
    return true;
}

bool setNameForGame(const std::string &gameDirectory,
                    const std::string &version, std::string *set) {
    return installationName(gameDirectory, {}, version, set);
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
    kiki::spike2::SetName found;
    if (!name || !kiki::spike2::parseRomName(base, &found) ||
        (!editions && found.set.size() != base.size())) return false;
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
