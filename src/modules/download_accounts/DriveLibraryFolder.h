#pragma once

#include "GoogleDriveEntry.h"
#include <cwctype>
#include <functional>
#include <string_view>
#include <vector>

namespace kiki::native::google_drive {
using LibraryFolderLookup = std::function<bool(const std::wstring &, std::vector<DriveEntry> *, std::wstring *)>;

// Resolve shared resources in the new layout, retaining the legacy root layout.
// Listings come from the gateway, so discovery never substitutes for authorization.
inline bool findLibraryFolder(const std::vector<DriveEntry> &root, std::wstring_view name,
        const LibraryFolderLookup &list, std::wstring *folder, std::wstring *error) {
    const auto same = [](std::wstring_view a, std::wstring_view b) {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i)
            if (std::towlower(a[i]) != std::towlower(b[i])) return false;
        return true;
    };
    const auto find = [&](const auto &entries, std::wstring_view target, std::wstring *id) {
        id->clear();
        for (const auto &entry : entries) {
            if (!entry.folder || !same(entry.name, target)) continue;
            if (!id->empty() && *id != entry.id) {
                *error = L"More than one shared " + std::wstring(target) + L" folder was found.";
                return false;
            }
            *id = entry.id;
        }
        return true;
    };
    folder->clear();
    error->clear();
    std::wstring extras;
    if (!find(root, L"_EXTRAS_", &extras)) return false;
    if (!extras.empty()) {
        std::vector<DriveEntry> entries;
        if (list(extras, &entries, error)) {
            if (!find(entries, name, folder)) return false;
            if (!folder->empty()) return true;
        } else {
            // A separately shared legacy folder can still be used independently.
            std::wstring legacy, legacyError = *error;
            if (!find(root, name, &legacy)) return false;
            if (legacy.empty()) { *error = legacyError; return false; }
            *folder = legacy;
            error->clear();
            return true;
        }
    }
    if (!find(root, name, folder)) return false;
    if (!folder->empty()) return true;
    *error = L"The " + std::wstring(name) + L" folder is not shared with your Google account or has not been published.";
    return false;
}
} // namespace kiki::native::google_drive
