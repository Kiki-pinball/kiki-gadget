#pragma once

#include <string>

namespace kiki::native::rom_association {

enum class Compatibility {
    Compatible,
    TableProfileMissing,
    TableProfileMalformed,
    DifferentGame,
    DifferentVersion,
};

Compatibility compareTableProfileWithExtractedRom(
    const std::wstring &tableProfileId, const std::string &romGameId,
    const std::string &romVersion);

bool canAssociateWithoutWarning(Compatibility compatibility);

}  // namespace kiki::native::rom_association
