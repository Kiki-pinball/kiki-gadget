#include "ZipDetail.h"

#include <filesystem>
#include <vector>

namespace fs = std::filesystem;

namespace kiki::native::zip::detail {

void setError(std::wstring *out, const std::wstring &message) {
    if (out) *out = message;
}

#ifdef _WIN32
std::wstring nativePath(const std::wstring &path) {
    return extendedLengthPath(path);
}

bool createDirectoryTree(const std::wstring &path, std::wstring *error) {
    // Walk up to an existing parent. Iterating from root_path() would lose
    // the server and try to create the server and share as local folders.
    fs::path current(absoluteWindowsPath(path));
    std::vector<fs::path> missing;
    while (!current.empty()) {
        const auto native = nativePath(current.native());
        const DWORD attributes = GetFileAttributesW(native.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY)) break;
        const DWORD code = attributes == INVALID_FILE_ATTRIBUTES ? GetLastError() : ERROR_DIRECTORY;
        if (code != ERROR_FILE_NOT_FOUND && code != ERROR_PATH_NOT_FOUND) {
            setError(error, L"Cannot access ZIP directory " + current.wstring() + L": " + windowsError(code));
            return false;
        }
        missing.push_back(current);
        const auto parent = current.parent_path();
        if (parent == current) {
            setError(error, L"Cannot access ZIP directory " + path + L".");
            return false;
        }
        current = parent;
    }
    if (current.empty()) {
        setError(error, L"Cannot resolve ZIP directory " + path + L".");
        return false;
    }
    for (auto it = missing.rbegin(); it != missing.rend(); ++it) {
        current = *it;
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
