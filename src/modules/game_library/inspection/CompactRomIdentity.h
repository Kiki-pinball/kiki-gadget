#pragma once

#include "modules/game_import/archive/rom_set/RomSet.h"
#include "platform/ImportFile.h"
#include <kiki/kiki_game_formats.h>
#include <string_view>

namespace kiki::native::inspect::detail {

// The catalog supplies a display version for a renamed ZIP. At launch the
// runtime can refine it from the actual executable, even for a modified set.
inline bool compactIdentity(const std::wstring &path, io::File &file,
                            const rom_set::SetInspection &set, rom_set::SetName *name) {
    if (rom_set::recognizeSetPath(path, name)) return true;
    const auto directory = kiki::spike2::gameDirectory(
        [&](std::uint64_t offset, void *out, std::size_t bytes) {
            return offset <= set.gameBytes && bytes <= set.gameBytes - offset &&
                file.read(set.gameOffset + offset, out, bytes);
        });
    if (directory.empty()) return false;
    struct Pair { std::string_view system, profile; };
    static constexpr Pair profiles[] = {
#include <kiki_profile_pairs.inc>
    };
    for (const auto &title : kiki::spike2::kTitleStems) {
        if (directory != title.gameDirectory) continue;
        const std::string id = title.profileGame ? title.profileGame : title.gameDirectory;
        std::string version;
        for (const auto &pair : profiles) {
            if (pair.system != "spike2") continue;
            const auto slash = pair.profile.find('/');
            if (slash == std::string_view::npos ||
                kiki::spike2::lower(std::string(pair.profile.substr(0, slash))) != id) continue;
            const std::string candidate(pair.profile.substr(slash + 1));
            if (version.empty() || kiki::spike2::versionNumber(candidate) >
                                   kiki::spike2::versionNumber(version))
                version = candidate;
        }
        *name = {{}, directory, version, id};
        return true;
    }
    return false;
}

}  // namespace kiki::native::inspect::detail
