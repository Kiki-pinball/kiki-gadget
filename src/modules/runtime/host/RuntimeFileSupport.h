#pragma once

#include "../../../platform/windows/PortableEnvironment.h"

#include <cstdio>
#include <filesystem>

namespace kiki::native::detail {

inline bool writeFileReplacing(const std::filesystem::path &target,
                        const BYTE *bytes, DWORD size, std::wstring *error) {
    const std::filesystem::path temporary =
        target.parent_path() / (target.filename().wstring() + L".tmp");
    FILE *file = _wfopen(temporary.c_str(), L"wb");
    if (!file) {
        if (error)
            *error = L"Cannot create " + temporary.wstring();
        return false;
    }
    const bool written = fwrite(bytes, 1, size, file) == size;
    const bool closed = fclose(file) == 0;
    if (!written || !closed) {
        DeleteFileW(temporary.c_str());
        if (error) *error = L"Cannot write " + temporary.wstring();
        return false;
    }
    if (!MoveFileExW(temporary.c_str(), target.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        const DWORD code = GetLastError();
        DeleteFileW(temporary.c_str());
        if (error)
            *error = L"Cannot replace " + target.wstring() + L": " +
                     windowsError(code);
        return false;
    }
    return true;
}

}  // namespace kiki::native::detail
