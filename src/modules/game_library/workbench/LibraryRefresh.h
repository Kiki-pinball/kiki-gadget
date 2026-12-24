#pragma once

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <string>
#include <vector>

namespace kiki::native::workbench {
// A per-game table check deliberately never walks ROM roots or other games.
// Enumeration failures propagate so an unavailable folder cannot erase inventory.
inline std::vector<std::wstring> refreshGameTableFiles(const std::wstring &directory) {
    std::vector<std::wstring> files;
    for (const auto &entry : std::filesystem::directory_iterator(directory)) {
        auto extension = entry.path().extension().wstring();
        for (auto &ch : extension) ch = std::towlower(ch);
        if (extension == L".vpx" && entry.is_regular_file())
            files.push_back(entry.path().wstring());
    }
    std::sort(files.begin(), files.end());
    return files;
}
} // namespace kiki::native::workbench
