#include "RomSet.h"

#include <cwctype>

namespace kiki::native::rom_set {
namespace {

struct TitleStem {
    const char *gameDirectory;
    const char *stem;
    const char *modelSuffix;
    const char *profileGame = nullptr;
};

// PinMAME stems are independent of release numbers and executable contents.
constexpr TitleStem kTitleStems[] = {
    {"aerosmith", "aero", ""},
    {"aerosmith_le", "aero", "h"},
    {"avengers_infinity_le", "aiq", "h"},
    {"avengers_infinity_pro", "aiq", ""},
    {"batman", "bm66", "h", "batman_66"},
    {"beatles", "beatles", "h", "beatles_diamond"},
    {"deadpool_le", "dpool", "h"},
    {"deadpool_pro", "dpool", ""},
    {"dungeons_and_dragons_le", "dnd", "h"},
    {"dungeons_and_dragons_pro", "dnd", ""},
    {"elvira3", "ehoh", "h"},
    {"foo_fighters_le", "ff", "h"},
    {"foo_fighters_pro", "ff", ""},
    {"godzilla_le", "godzilla", "h"},
    {"godzilla_pro", "godzilla", ""},
    {"guardians", "gotg", ""},
    {"guardians_le", "gotg", "h"},
    {"iron_maiden_le", "iron", "h"},
    {"iron_maiden_pro", "iron", ""},
    {"james_bond_60th_le", "jb60", "h"},
    {"james_bond_le", "jb007", "h"},
    {"james_bond_pro", "jb007", ""},
    {"jaws_le", "jaws", "h"},
    {"jaws_pro", "jaws", ""},
    {"john_wick_le", "jw", "h"},
    {"john_wick_pro", "jw", ""},
    {"jurassic_park_le", "jpark", "h"},
    {"jurassic_park_pro", "jpark", ""},
    {"jurassic_park_the_pin", "jpark", "e"},
    {"king_kong_le", "kkong", "h"},
    {"king_kong_pro", "kkong", ""},
    {"led_zeppelin_le", "lz", "h"},
    {"led_zeppelin_pro", "lz", ""},
    {"mando_le", "mando", "h", "mandalorian_le"},
    {"mando_pro", "mando", ""},
    {"metallica_spike", "mtlr", "h", "metallica_remastered_le"},
    {"munsters_le", "munsters", "h"},
    {"munsters_pro", "munsters", ""},
    {"rush_le", "rush", "h"},
    {"rush_pro", "rush", ""},
    {"star_wars_elg", "swars", "e"},
    {"star_wars_le", "swars", "h"},
    {"star_wars_pro", "swars", ""},
    {"stranger_things", "stp", ""},
    {"stranger_things_le", "stle", "h"},
    {"sword_of_rage_le", "bksor", "h"},
    {"sword_of_rage_pro", "bksor", ""},
    {"turtles_le", "tmnt", "h", "tmnt_le"},
    {"turtles_pro", "tmnt", "", "tmnt_pro"},
    {"uncanny_xmen_le", "uxm", "h"},
    {"uncanny_xmen_pro", "uxm", ""},
    {"venom_le", "venom", "h"},
    {"venom_pro", "venom", ""},
#ifdef KIKI_ROM_SET_CATALOG
#include KIKI_ROM_SET_CATALOG
#endif
#ifdef KIKI_ROM_SET_TEST_FIXTURES
    {"sample_le", "sample", "h"},
#endif
};

bool allDigits(const std::string &text) {
    if (text.empty()) return false;
    for (const char c : text)
        if (c < '0' || c > '9') return false;
    return true;
}

// M.mm.p becomes M, mm padded to two digits, and p only when it is not 0.
bool versionDigits(const std::string &version, std::string *digits) {
    const auto first = version.find('.');
    const auto second = first == std::string::npos
        ? std::string::npos : version.find('.', first + 1);
    if (second == std::string::npos ||
        version.find('.', second + 1) != std::string::npos)
        return false;
    const std::string major = version.substr(0, first);
    const std::string minor = version.substr(first + 1, second - first - 1);
    const std::string patch = version.substr(second + 1);
    if (!allDigits(major) || !allDigits(minor) || !allDigits(patch) ||
        minor.size() > 2)
        return false;
    *digits = major + (minor.size() == 1 ? "0" : "") + minor;
    if (patch.find_first_not_of('0') != std::string::npos) *digits += patch;
    return true;
}

}  // namespace

bool setNameForGame(const std::string &gameDirectory,
                    const std::string &version, std::string *set) {
    std::string digits;
    if (!set || !versionDigits(version, &digits)) return false;
    for (const TitleStem &title : kTitleStems)
        if (gameDirectory == title.gameDirectory) {
            *set = std::string(title.stem) + "_" + digits + title.modelSuffix;
            return true;
        }
    return false;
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
    const auto separator = set.rfind('_');
    if (!name || separator == std::string::npos) return false;
    const std::string stem = set.substr(0, separator);
    std::string digits = set.substr(separator + 1);
    std::string suffix;
    if (!digits.empty() && (digits.back() == 'h' || digits.back() == 'e')) {
        suffix = digits.substr(digits.size() - 1);
        digits.pop_back();
    }
    // One major digit, two minor digits, then any patch digits.
    if (!allDigits(digits) || digits.size() < 3) return false;
    std::string patch = digits.substr(3);
    const std::string version = digits.substr(0, 1) + "." + digits.substr(1, 2) +
        "." + (patch.empty() ? "0" : patch);
    for (const TitleStem &title : kTitleStems)
        if (stem == title.stem && suffix == title.modelSuffix) {
            std::string canonical;
            // Refuse spellings the forward rule would not produce (dpool_1160h).
            if (!setNameForGame(title.gameDirectory, version, &canonical) ||
                canonical != set)
                return false;
            *name = {set, title.gameDirectory, version,
                     title.profileGame ? title.profileGame : title.gameDirectory};
            return true;
        }
    return false;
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
    for (auto i = start; i < dot; ++i) {
        const auto c = path[i];
        if (editions && c == L'_' && i + 1 < dot && parseSetName(base, name)) return true;
        if (c > 0x7f) return false;
        base.push_back(static_cast<char>(c >= L'A' && c <= L'Z' ? c + 32 : c));
    }
    return parseSetName(base, name);
}

bool setNameForPath(const std::wstring &path, SetName *name) {
    return parsePath(path, name, false);
}

bool recognizeSetPath(const std::wstring &path, SetName *name) {
    return parsePath(path, name, true);
}

}  // namespace kiki::native::rom_set
