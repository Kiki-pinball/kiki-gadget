#pragma once

#include "../../game_import/archive/rom_set/RomSet.h"
#include "../../vpx/saves/SaveSnapshots.h"

#include <algorithm>
#include <cwctype>

namespace kiki::native::rom_launch {

// Saves belong to the executable, not the surrounding ROM assets. Never
// fall back to hashing an entire ZIP if its executable cannot be located.
inline bool resolveSnapshotGameRange(save_snapshots::Identity *identity,
                                     std::wstring *error) {
    auto extension = identity->game.extension().wstring();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](wchar_t c) { return std::towlower(c); });
    identity->gameOffset = identity->gameBytes = 0;
    if (extension != L".zip") return true;
    rom_set::SetInspection set;
    if (!rom_set::inspectRomSet(identity->game.wstring(), &set, error)) return false;
    if (!set.gameBytes) {
        if (error) *error = L"The ROM set's game executable is empty.";
        return false;
    }
    identity->gameOffset = set.gameOffset;
    identity->gameBytes = set.gameBytes;
    return true;
}

} // namespace kiki::native::rom_launch
