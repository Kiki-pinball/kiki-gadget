#pragma once

#include "RomSet.h"
#include "platform/ImportFile.h"

namespace kiki::native::rom_set {

// The filename follows the ROM between folders. Keep historical paths for
// stock sets, extracted roots and arbitrarily renamed self-contained images.
inline std::wstring editionName(const std::wstring &image) {
    const auto dot = image.find_last_of(L'.');
    if (dot == std::wstring::npos || !io::equalCase(image.substr(dot), L".zip")) return {};
    SetName set;
    if (setNameForPath(image, &set)) return {};
    if (!recognizeSetPath(image, &set)) {
        // An unrecognized compact name has its base set in the companion.
        std::error_code error;
        if (!std::filesystem::is_regular_file(io::path(image + vpmuSuffix), error)) return {};
    }
    auto name = io::name(io::path(image).filename());
#ifdef _WIN32
    // The Windows library treats case-only path changes as the same ROM.
    CharLowerBuffW(name.data(), static_cast<DWORD>(name.size()));
#endif
    return name;
}

inline std::wstring editionState(const std::wstring &stock, const std::wstring &edition) {
    if (edition.empty() || stock.empty()) return stock;
    const auto path = io::path(stock);
    // Upgrade discovery looks at siblings, snapshots and backups at the
    // grandparent. Give each edition its own tree and keep the profile leaf.
    return io::name(path.parent_path() / "editions" / io::path(edition) / "states" / path.filename());
}

} // namespace kiki::native::rom_set
