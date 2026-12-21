#pragma once

#include <algorithm>
#include <cstdint>
#include <cwctype>
#include <filesystem>
#include <string>
#include <vector>

namespace kiki::native::workbench {
// Returning from another app is only a hint that external files may have
// changed. Explicit refreshes and completed installs bypass this cooldown.
class LibraryRefreshSchedule {
public:
    static constexpr std::uint64_t interval = 10 * 60 * 1000;
    bool due(std::uint64_t now) const { return now >= next_; }
    void noteRefresh(std::uint64_t now) { next_ = now + interval; }
private:
    std::uint64_t next_ = 0;
};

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
