#pragma once

#include <windows.h>
#include <filesystem>
#include <optional>
#include <string>

namespace kiki::native {

// A cheap invalidation token, not an authenticity check. ChangeTime catches
// rewrites that preserve the modification time; file IDs catch replacement.
struct FileRevision {
    DWORD volume = 0, indexHigh = 0, indexLow = 0;
    DWORD sizeHigh = 0, sizeLow = 0;
    LONGLONG written = 0, changed = 0, created = 0;

    bool operator==(const FileRevision &other) const {
        return volume == other.volume && indexHigh == other.indexHigh &&
            indexLow == other.indexLow && sizeHigh == other.sizeHigh &&
            sizeLow == other.sizeLow && written == other.written &&
            changed == other.changed && created == other.created;
    }
    bool operator!=(const FileRevision &other) const { return !(*this == other); }
};

inline std::optional<FileRevision> fileRevision(const std::filesystem::path &path) {
    const auto file = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return {};
    BY_HANDLE_FILE_INFORMATION identity{};
    FILE_BASIC_INFO times{};
    const bool valid = GetFileInformationByHandle(file, &identity) &&
        !(identity.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
        GetFileInformationByHandleEx(file, FileBasicInfo, &times, sizeof(times));
    CloseHandle(file);
    if (!valid) return {};
    return FileRevision{identity.dwVolumeSerialNumber, identity.nFileIndexHigh,
        identity.nFileIndexLow, identity.nFileSizeHigh, identity.nFileSizeLow,
        times.LastWriteTime.QuadPart, times.ChangeTime.QuadPart,
        times.CreationTime.QuadPart};
}

inline std::wstring fileRevisionToken(const std::filesystem::path &path) {
    const auto value = fileRevision(path);
    if (!value) return {};
    const auto &r = *value;
    return std::to_wstring(r.volume) + L":" + std::to_wstring(r.indexHigh) + L":" +
        std::to_wstring(r.indexLow) + L":" + std::to_wstring(r.sizeHigh) + L":" +
        std::to_wstring(r.sizeLow) + L":" + std::to_wstring(r.written) + L":" +
        std::to_wstring(r.changed) + L":" + std::to_wstring(r.created);
}
} // namespace kiki::native
