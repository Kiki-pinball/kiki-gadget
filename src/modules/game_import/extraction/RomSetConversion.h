#pragma once

#include "RomSetInstallation.h"

namespace kiki::native::inspect { struct RootReport; }

namespace kiki::native::rom_set_install {

// Identity-only lookup: a retained extraction may already have a matching set.
std::wstring existingConvertedSet(const std::wstring &root, const inspect::RootReport &report);

// Legacy Windows extractions do not retain authoritative Linux metadata and
// may have overwritten case-colliding files. Rebuild from the matching card,
// compare the game identity and executable, then publish beside the old root.
// Neither the original root nor any save directory is changed or removed.
bool convertInstallation(const std::wstring &root, const std::wstring &image,
                         Result *result, std::wstring *error,
                         const extract::ProgressCallback &progress = {});

}  // namespace kiki::native::rom_set_install
