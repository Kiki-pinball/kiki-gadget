#include "RomAssociation.h"

#include "../../../platform/windows/PortableEnvironment.h"

#include <algorithm>
#include <cwctype>

namespace kiki::native::rom_association {
namespace {

std::wstring lowercase(std::wstring value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](wchar_t character) { return std::towlower(character); });
    return value;
}

}  // namespace

Compatibility compareTableProfileWithExtractedRom(
    const std::wstring &tableProfileId, const std::string &romGameId,
    const std::string &romVersion) {
    if (tableProfileId.empty()) return Compatibility::TableProfileMissing;
    const size_t separator = tableProfileId.find(L'/');
    if (separator == std::wstring::npos || separator == 0 ||
        separator + 1 >= tableProfileId.size() || romGameId.empty() ||
        romVersion.empty())
        return Compatibility::TableProfileMalformed;

    const std::wstring expectedGame = lowercase(
        tableProfileId.substr(0, separator));
    const std::wstring expectedVersion = lowercase(
        tableProfileId.substr(separator + 1));
    if (expectedGame != lowercase(wide(romGameId)))
        return Compatibility::DifferentGame;
    if (expectedVersion != lowercase(wide(romVersion)))
        return Compatibility::DifferentVersion;
    return Compatibility::Compatible;
}

bool canAssociateWithoutWarning(Compatibility compatibility) {
    return compatibility == Compatibility::Compatible ||
           compatibility == Compatibility::DifferentVersion ||
           compatibility == Compatibility::TableProfileMissing;
}

}  // namespace kiki::native::rom_association
