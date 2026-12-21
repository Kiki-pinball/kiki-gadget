#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "GameDiscoveryFilesystem.h"

#include "platform/windows/PortableEnvironment.h"

#include <windows.h>

#include <algorithm>
#include <cwctype>

namespace kiki::native::game_discovery_detail {

std::wstring lower(std::wstring value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](wchar_t character) { return std::towlower(character); });
    return value;
}

std::wstring fileNameOf(const std::wstring &path) {
    const size_t separator = path.find_last_of(L"\\/");
    return separator == std::wstring::npos ? path : path.substr(separator + 1);
}

std::wstring environment(const wchar_t *name) {
    const DWORD needed = GetEnvironmentVariableW(name, nullptr, 0);
    if (!needed) return {};
    std::vector<wchar_t> buffer(needed);
    const DWORD written = GetEnvironmentVariableW(name, buffer.data(), needed);
    return written ? std::wstring(buffer.data(), written) : std::wstring();
}

std::wstring iniValue(const std::wstring &path, const wchar_t *key) {
    std::vector<wchar_t> buffer(32768);
    const DWORD length = GetPrivateProfileStringW(
        L"Plugin.Kiki", key, L"", buffer.data(),
        static_cast<DWORD>(buffer.size()), path.c_str());
    return std::wstring(buffer.data(), length);
}

std::wstring projectValue(const std::wstring &path, const wchar_t *key) {
    std::vector<wchar_t> buffer(32768);
    const DWORD length = GetPrivateProfileStringW(
        L"project", key, L"", buffer.data(),
        static_cast<DWORD>(buffer.size()), path.c_str());
    return std::wstring(buffer.data(), length);
}

std::vector<std::wstring> childDirectories(const std::wstring &root) {
    std::vector<std::wstring> result;
    WIN32_FIND_DATAW data{};
    HANDLE search = FindFirstFileW(joinPath(root, L"*").c_str(), &data);
    if (search == INVALID_HANDLE_VALUE) return result;
    do {
        if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
            wcscmp(data.cFileName, L".") == 0 ||
            wcscmp(data.cFileName, L"..") == 0)
            continue;
        result.push_back(joinPath(root, data.cFileName));
    } while (FindNextFileW(search, &data));
    FindClose(search);
    return result;
}

std::vector<std::wstring> iniFiles(const std::wstring &root) {
    std::vector<std::wstring> result;
    WIN32_FIND_DATAW data{};
    HANDLE search = FindFirstFileW(joinPath(root, L"*.ini").c_str(), &data);
    if (search == INVALID_HANDLE_VALUE) return result;
    do {
        if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
            result.push_back(joinPath(root, data.cFileName));
    } while (FindNextFileW(search, &data));
    FindClose(search);
    std::sort(result.begin(), result.end(),
              [](const auto &left, const auto &right) {
                  return _wcsicmp(left.c_str(), right.c_str()) < 0;
              });
    return result;
}

std::vector<std::wstring> tableFiles(const std::wstring &root) {
    std::vector<std::wstring> result;
    WIN32_FIND_DATAW data{};
    HANDLE search = FindFirstFileW(joinPath(root, L"*.vpx").c_str(), &data);
    if (search == INVALID_HANDLE_VALUE) return result;
    do {
        if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
            result.push_back(joinPath(root, data.cFileName));
    } while (FindNextFileW(search, &data));
    FindClose(search);
    std::sort(result.begin(), result.end(),
              [](const auto &left, const auto &right) {
                  return _wcsicmp(left.c_str(), right.c_str()) < 0;
              });
    return result;
}

void appendUnique(std::vector<std::wstring> *paths,
                  std::set<std::wstring> *seen, const std::wstring &path) {
    if (!directoryExists(path)) return;
    if (seen->insert(lower(path)).second) paths->push_back(path);
}

}  // namespace kiki::native::game_discovery_detail
