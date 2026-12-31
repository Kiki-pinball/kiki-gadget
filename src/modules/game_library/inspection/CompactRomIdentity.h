#pragma once

#include "modules/game_import/archive/rom_set/RomSet.h"

namespace kiki::native::inspect::detail {

// A staged file has a temporary name. Its caller supplies the resolved base set.
// For an arbitrary filename, a previous manual choice lives in the matching
// system companion. Never take an identity from a different game archive.
inline bool compactIdentity(const std::wstring &path, const std::string &base,
                            rom_set::SetName *name) {
    if (!base.empty()) return rom_set::parseSetName(base, name);
    if (rom_set::recognizeSetPath(path, name)) return true;
    const auto system = rom_set::systemPath(path);
    std::vector<std::uint8_t> bytes;
    std::uint64_t size = 0;
    return system != path &&
        rom_set::readRomSetMember(system, rom_set::kProfileMember, 128, &bytes, &size, nullptr) &&
        size == bytes.size() && rom_set::parseSetName(std::string(bytes.begin(), bytes.end()), name);
}

}  // namespace kiki::native::inspect::detail
