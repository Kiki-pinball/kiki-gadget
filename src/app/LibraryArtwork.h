#pragma once

#include "modules/game_library/discovery/GameDiscovery.h"
#include "modules/game_library/workbench/Workbench.h"

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <map>

namespace kiki::gadget_app {

// Artwork is presentation metadata, not a runnable ROM choice. Discovery
// rebuilds entries before their controller inspection completes; that must
// not hide an existing image or make refresh differ from startup.
inline std::wstring libraryArtworkRoot(const kiki::native::TableEntry &table,
    const kiki::native::workbench::GameSelection *selection) {
    if (selection && !selection->romRoot.empty()) return selection->romRoot;
    return table.extractedRomRoots.size() == 1 ? table.extractedRomRoots.front() : std::wstring();
}

inline std::wstring libraryArtworkKey(const std::wstring &root) {
    auto key = std::filesystem::path(root).lexically_normal().wstring();
    std::transform(key.begin(), key.end(), key.begin(),
                   [](wchar_t value) { return std::towlower(value); });
    return key;
}

// Resolve presentation from the current preference and ROM association. An
// inventory snapshot's final image may contain a custom choice since removed
// by the user, so only its inferred-root cache is reusable at publication.
inline std::wstring libraryArtworkPath(const kiki::native::TableEntry &table,
    const kiki::native::workbench::GameSelection *selection,
    const std::wstring &customArtwork,
    const std::map<std::wstring, std::wstring> &inferredArtwork) {
    if (!customArtwork.empty()) return customArtwork;
    const auto root = libraryArtworkRoot(table, selection);
    if (root.empty()) return {};
    const auto found = inferredArtwork.find(libraryArtworkKey(root));
    return found == inferredArtwork.end() ? std::wstring() : found->second;
}

} // namespace kiki::gadget_app
