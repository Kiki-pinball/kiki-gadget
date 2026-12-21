#pragma once

#include <cstdint>
#include <cwctype>
#include <filesystem>
#include <string>
#include <vector>
#include <windows.h>

namespace kiki::native::workbench {
struct NewerTable {
    std::wstring path;
    std::wstring fingerprint;
    bool newerByCreation = false;
    std::wstring legacyFingerprint;
};

inline bool shouldOfferNewerTable(const std::wstring &preference,
                                 const std::wstring &ignored,
                                 const NewerTable &candidate, bool manual = false,
                                 bool explicitRefresh = false) {
    if (explicitRefresh) return !candidate.path.empty();
    return !manual && preference != L"never" && !candidate.path.empty() &&
           candidate.fingerprint != ignored &&
           (candidate.legacyFingerprint.empty() || candidate.legacyFingerprint != ignored);
}

inline const wchar_t *tableSelectionMode(bool manual, const std::wstring &preference) {
    if (manual) return L"Manual";
    if (preference == L"always") return L"Automatic";
    if (preference == L"never") return L"Manual (global setting)";
    return L"Ask before switching";
}

// Only siblings of the selected table are eligible. File names and version
// numbers do not establish recency. Compare each file's later creation/modified
// date so conflicting date orderings cannot switch back and forth.
inline NewerTable findNewerTable(const std::wstring &selected,
                                const std::vector<std::wstring> &files) {
    namespace fs = std::filesystem;
    const auto normalized = [](const fs::path &path) {
        auto text = path.lexically_normal().generic_wstring();
        for (auto &ch : text) ch = std::towlower(ch);
        return text;
    };
    const auto recency = [](const fs::path &path, std::uint64_t &time,
                            bool &byCreation) {
        WIN32_FILE_ATTRIBUTE_DATA attributes{};
        if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &attributes) ||
            (attributes.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return false;
        const auto ticks = [](FILETIME value) {
            return (static_cast<std::uint64_t>(value.dwHighDateTime) << 32) | value.dwLowDateTime;
        };
        const auto created = ticks(attributes.ftCreationTime);
        const auto modified = ticks(attributes.ftLastWriteTime);
        byCreation = created > modified;
        time = byCreation ? created : modified;
        return true;
    };
    std::error_code error;
    if (selected.empty() || !fs::is_regular_file(selected, error) || error) return {};
    std::uint64_t currentTime = 0;
    bool currentByCreation = false;
    if (!recency(selected, currentTime, currentByCreation)) return {};
    const auto folder = normalized(fs::path(selected).parent_path());
    const auto current = normalized(selected);
    auto newestTime = currentTime;
    std::wstring newest;
    bool tied = false;
    bool newestByCreation = false;
    for (const auto &file : files) {
        const fs::path path(file);
        if (normalized(path.parent_path()) != folder || normalized(path) == current ||
            normalized(path.extension()) != L".vpx") continue;
        if (!fs::is_regular_file(path, error) || error) continue;
        std::uint64_t fileTime = 0;
        bool byCreation = false;
        if (!recency(path, fileTime, byCreation) || fileTime <= currentTime) continue;
        if (fileTime > newestTime) {
            newest = file;
            newestTime = fileTime;
            newestByCreation = byCreation;
            tied = false;
        } else if (fileTime == newestTime && normalized(file) != normalized(newest)) {
            tied = true;
        }
    }
    // Do not make an arbitrary choice between equally new variants.
    if (newest.empty() || tied) return {};
    const auto modified = fs::last_write_time(newest, error);
    if (error) return {};
    const auto prefix = current + L"|" + normalized(newest) + L"|";
    const auto modifiedStamp = std::to_wstring(modified.time_since_epoch().count());
    const auto legacy = prefix + modifiedStamp;
    // Older declines did not capture creation dates. Honor them until the
    // modification time changes, even if creation now determines recency.
    const auto fingerprint = newestByCreation
        ? prefix + L"created:" + std::to_wstring(newestTime) + L"|modified:" + modifiedStamp
        : legacy;
    return {newest, fingerprint, newestByCreation, legacy};
}
} // namespace kiki::native::workbench
