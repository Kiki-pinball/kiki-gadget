#pragma once

#include "RomSet.h"
#include "platform/ImportFile.h"

namespace kiki::native::rom_set {

// A modified set needs an explicit image choice when VPX would otherwise
// select the stock ZIP. Both use the table's normal profile and save path.
inline bool isModifiedSet(const std::wstring &image) {
    const auto dot = image.find_last_of(L'.');
    if (dot == std::wstring::npos || !io::equalCase(image.substr(dot), L".zip")) return false;
    SetName set;
    if (setNameForPath(image, &set)) return false;
    if (recognizeSetPath(image, &set)) return true;
    // An arbitrary compact name has its base profile in the companion.
    std::error_code error;
    return std::filesystem::is_regular_file(io::path(image + vpmuSuffix), error);
}

} // namespace kiki::native::rom_set
