#include "ZipDetail.h"

#include <algorithm>
#include <filesystem>

namespace fs = std::filesystem;

namespace kiki::native::zip::detail {

void setError(std::wstring *out, const std::wstring &message) {
    if (out) *out = message;
}

#ifdef _WIN32
std::wstring nativePath(const std::wstring &path) {
    if (path.rfind(L"\\\\?\\", 0) == 0) return path;
    std::error_code failure;
    std::wstring value = fs::absolute(fs::path(path), failure).wstring();
    if (failure) value = path;
    std::replace(value.begin(), value.end(), L'/', L'\\');
    if (value.rfind(L"\\\\", 0) == 0)
        return L"\\\\?\\UNC\\" + value.substr(2);
    return L"\\\\?\\" + value;
}

bool createDirectoryTree(const std::wstring &path, std::wstring *error) {
    std::error_code failure;
    const fs::path absolute = fs::absolute(fs::path(path), failure);
    if (failure || absolute.root_path().empty()) {
        setError(error, L"Cannot resolve ZIP directory " + path + L".");
        return false;
    }
    fs::path current = absolute.root_path();
    for (const fs::path &part : absolute.relative_path()) {
        current /= part;
        const std::wstring native = nativePath(current.wstring());
        if (CreateDirectoryW(native.c_str(), nullptr)) continue;
        const DWORD code = GetLastError();
        const DWORD attributes = GetFileAttributesW(native.c_str());
        if (code == ERROR_ALREADY_EXISTS &&
            attributes != INVALID_FILE_ATTRIBUTES &&
            (attributes & FILE_ATTRIBUTE_DIRECTORY))
            continue;
        setError(error, L"Cannot create ZIP directory " + current.wstring() +
                            L": " + windowsError(code));
        return false;
    }
    return true;
}

bool removeTree(const std::wstring &path) {
    const std::wstring native = nativePath(path);
    const DWORD attributes = GetFileAttributesW(native.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES)
        return GetLastError() == ERROR_FILE_NOT_FOUND ||
               GetLastError() == ERROR_PATH_NOT_FOUND;
    if (!(attributes & FILE_ATTRIBUTE_DIRECTORY))
        return DeleteFileW(native.c_str()) != FALSE;
    std::wstring pattern = native;
    if (!pattern.empty() && pattern.back() != L'\\') pattern += L'\\';
    pattern += L'*';
    WIN32_FIND_DATAW found{};
    HANDLE search = FindFirstFileW(pattern.c_str(), &found);
    bool ok = search != INVALID_HANDLE_VALUE;
    if (search != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(found.cFileName, L".") == 0 ||
                wcscmp(found.cFileName, L"..") == 0)
                continue;
            if (!removeTree((fs::path(path) / found.cFileName).wstring()))
                ok = false;
        } while (FindNextFileW(search, &found));
        if (GetLastError() != ERROR_NO_MORE_FILES) ok = false;
        FindClose(search);
    } else if (GetLastError() == ERROR_FILE_NOT_FOUND) {
        ok = true;
    }
    return RemoveDirectoryW(native.c_str()) != FALSE && ok;
}
#else
std::wstring nativePath(const std::wstring &path) { return path; }
#endif

}  // namespace kiki::native::zip::detail
