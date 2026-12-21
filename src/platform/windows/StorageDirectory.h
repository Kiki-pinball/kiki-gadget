#pragma once

#include "PortableEnvironment.h"
#include <filesystem>
#include <vector>

namespace kiki::native {

// MinGW canonical() can return the spelling of an NTFS junction. Ask the
// opened directory for its physical path, including junctions in ancestors.
// For an uncreated destination, resolve its nearest existing parent first.
inline std::filesystem::path physicalStoragePath(const std::filesystem::path &input,
                                                std::error_code &error) {
    namespace fs = std::filesystem;
    error.clear();
    fs::path parent = input.lexically_normal();
    std::vector<fs::path> suffix;
    for (; parent.is_absolute();) {
        const HANDLE directory = CreateFileW(extendedLengthPath(parent.wstring()).c_str(), 0,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
            FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        if (directory != INVALID_HANDLE_VALUE) {
            const DWORD length = GetFinalPathNameByHandleW(directory, nullptr, 0, FILE_NAME_NORMALIZED);
            std::wstring buffer(length, L'\0');
            const DWORD copied = length ? GetFinalPathNameByHandleW(directory, buffer.data(), length,
                FILE_NAME_NORMALIZED) : 0;
            const DWORD code = GetLastError();
            CloseHandle(directory);
            if (!copied || copied >= length) {
                error.assign(copied ? ERROR_INSUFFICIENT_BUFFER : code, std::system_category());
                return {};
            }
            buffer.resize(copied);
            fs::path result(displayPath(buffer));
            for (auto part = suffix.rbegin(); part != suffix.rend(); ++part) result /= *part;
            return result;
        }
        const DWORD code = GetLastError();
        const auto next = parent.parent_path();
        // Never treat a dangling junction or an offline drive as a new folder.
        if ((code != ERROR_FILE_NOT_FOUND && code != ERROR_PATH_NOT_FOUND) || next == parent ||
            GetFileAttributesW(extendedLengthPath(parent.wstring()).c_str()) != INVALID_FILE_ATTRIBUTES) {
            error.assign(code, std::system_category());
            return {};
        }
        suffix.push_back(parent.filename());
        parent = next;
    }
    error = std::make_error_code(std::errc::invalid_argument);
    return {};
}
}
