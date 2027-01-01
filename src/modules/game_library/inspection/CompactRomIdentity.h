#pragma once

#include "modules/game_import/archive/rom_set/RomSet.h"
#include "platform/ImportFile.h"
#include <kiki/kiki_rom_profiles.h>

namespace kiki::native::inspect::detail {

// The catalog supplies a display version for a renamed ZIP. At launch the
// runtime can refine it from the actual executable, even for a modified set.
inline bool compactIdentity(const std::wstring &path, io::File &file,
                            const rom_set::SetInspection &set, rom_set::SetName *name) {
    if (rom_set::recognizeSetPath(path, name)) return true;
    const kiki::spike2::RomAssociation association(io::path(path));
    const auto cached = [&](const std::string &profile) {
        const auto slash = profile.find('/');
        if (slash == std::string::npos) return false;
        const auto *machine = kiki::spike2::machineFor(kiki::spike2::lower(profile.substr(0, slash)));
        if (!machine || !kiki::spike2::validVersion(profile.substr(slash + 1))) return false;
        auto version = kiki::spike2::shortVersion(kiki::spike2::baseName(utf8(path)));
        if (version.empty()) version = profile.substr(slash + 1);
        *name = {{}, machine->directory, version, machine->game};
        return true;
    };
    // Changing the execution profile must not redirect an existing save.
    if (cached(association.detected)) return true;
    const auto *machine = kiki::spike2::gameMachine(
        [&](std::uint64_t offset, void *out, std::size_t bytes) {
            return offset <= set.gameBytes && bytes <= set.gameBytes - offset &&
                file.read(set.gameOffset + offset, out, bytes);
        });
    if (!machine) return cached(association.selected);
    const auto stem = kiki::spike2::baseName(utf8(path));
    const auto version = kiki::spike2::versionHint(stem);
    *name = {{}, machine->directory, version.empty() ? machine->latest : version, machine->game};
    return true;
}

}  // namespace kiki::native::inspect::detail
