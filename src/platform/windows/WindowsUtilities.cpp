#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "PortableEnvironment.h"

#include <algorithm>
#include <filesystem>
#include <string_view>

namespace kiki::native {

namespace {

void removeNativeTree(const std::wstring &native) {
    const DWORD attributes = GetFileAttributesW(native.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) return;
    if ((attributes & FILE_ATTRIBUTE_DIRECTORY) &&
        !(attributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
        WIN32_FIND_DATAW entry{};
        HANDLE found = FindFirstFileW(joinPath(native, L"*").c_str(), &entry);
        if (found != INVALID_HANDLE_VALUE) {
            do {
                const std::wstring_view name(entry.cFileName);
                if (name == L"." || name == L"..") continue;
                removeNativeTree(joinPath(native, entry.cFileName));
            } while (FindNextFileW(found, &entry));
            FindClose(found);
        }
    }
    SetFileAttributesW(native.c_str(), FILE_ATTRIBUTE_NORMAL);
    if (attributes & FILE_ATTRIBUTE_DIRECTORY)
        RemoveDirectoryW(native.c_str());
    else
        DeleteFileW(native.c_str());
}

}  // namespace

std::wstring windowsError(DWORD code) {
    wchar_t *buffer = nullptr;
    const DWORD length = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
            FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, code, 0, reinterpret_cast<wchar_t *>(&buffer), 0, nullptr);
    std::wstring message = length && buffer ? std::wstring(buffer, length)
                                             : L"Windows error " +
                                                   std::to_wstring(code);
    if (buffer) LocalFree(buffer);
    while (!message.empty() &&
           (message.back() == L'\r' || message.back() == L'\n' ||
            message.back() == L' '))
        message.pop_back();
    return message;
}

std::wstring directoryOf(const std::wstring &path) {
    const std::wstring::size_type separator = path.find_last_of(L"\\/");
    if (separator == std::wstring::npos) return L".";
    if (separator == 0) return path.substr(0, 1);
    return path.substr(0, separator);
}

std::wstring joinPath(const std::wstring &directory,
                      const std::wstring &name) {
    if (directory.empty()) return name;
    const wchar_t last = directory.back();
    return directory + (last == L'\\' || last == L'/' ? L"" : L"\\") + name;
}

bool regularFile(const std::wstring &path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES &&
           !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

bool directoryExists(const std::wstring &path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES &&
           (attributes & FILE_ATTRIBUTE_DIRECTORY);
}

std::string utf8(const std::wstring &text) {
    if (text.empty()) return {};
    const int length = WideCharToMultiByte(
        CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()),
        nullptr, 0, nullptr, nullptr);
    if (length <= 0) return {};
    std::string result(static_cast<size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
                        static_cast<int>(text.size()), result.data(), length,
                        nullptr, nullptr);
    return result;
}

std::wstring wide(const std::string &text) {
    if (text.empty()) return {};
    const int length = MultiByteToWideChar(
        CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()),
        nullptr, 0);
    if (length <= 0) return {};
    std::wstring result(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                        static_cast<int>(text.size()), result.data(), length);
    return result;
}

std::wstring absoluteWindowsPath(const std::wstring &path) {
    if (path.empty() || path.find(L'\0') != std::wstring::npos) return {};
    // On MinGW, fs::absolute adds a drive to UNC names and lexically_normal
    // collapses the two leading separators. Let Windows resolve dot segments.
    const DWORD capacity = GetFullPathNameW(path.c_str(), 0, nullptr, nullptr);
    if (!capacity) return {};
    std::wstring full(capacity, L'\0');
    const DWORD length = GetFullPathNameW(path.c_str(), capacity, full.data(), nullptr);
    if (!length || length >= capacity) return {};
    full.resize(length);
    return full;
}

std::wstring resolvedWindowsPath(const std::wstring &path) {
    const auto full = absoluteWindowsPath(path);
    // weakly_canonical also drops the UNC prefix, even on existing shares.
    if (full.empty() || full.rfind(L"\\\\", 0) == 0) return full;
    std::error_code failure;
    const auto physical = std::filesystem::weakly_canonical(full, failure);
    return failure ? full : physical.wstring();
}

std::wstring extendedLengthPath(const std::wstring &path) {
    if (path.rfind(L"\\\\?\\", 0) == 0 || path.rfind(L"\\??\\", 0) == 0)
        return path;
    const auto value = absoluteWindowsPath(path);
    if (value.empty()) return {};
    if (value.rfind(L"\\\\", 0) == 0)
        return L"\\\\?\\UNC\\" + value.substr(2);
    return L"\\\\?\\" + value;
}

std::wstring displayPath(const std::wstring &path) {
    if (path.rfind(L"\\\\?\\UNC\\", 0) == 0) return L"\\\\" + path.substr(8);
    if (path.rfind(L"\\\\?\\", 0) == 0) return path.substr(4);
    return path;
}

bool removeDirectoryTree(const std::wstring &path) {
    if (path.empty()) return false;
    const std::wstring native = extendedLengthPath(path);
    removeNativeTree(native);
    return GetFileAttributesW(native.c_str()) == INVALID_FILE_ATTRIBUTES;
}

}  // namespace kiki::native
