#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "RuntimeHostDetail.h"

#include "../loading/RuntimeInstallation.h"

#include <bcrypt.h>

#include <algorithm>
#include <array>
#include <cwctype>
#include <cstring>
#include <filesystem>
#include <memory>
#include <set>

namespace kiki::native::detail {

std::wstring fileNameOf(const std::wstring &path) {
    const size_t separator = path.find_last_of(L"\\/");
    return separator == std::wstring::npos ? path : path.substr(separator + 1);
}

bool ensureDirectory(const std::wstring &path, std::wstring *error) {
    std::error_code failure;
    std::filesystem::create_directories(std::filesystem::path(path), failure);
    if (!failure && directoryExists(path)) return true;
    if (error)
        *error = L"Cannot create directory " + path + L": " +
                 wide(failure.message());
    return false;
}

bool runtimeRootIsDirectoryLink(const std::wstring &path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES &&
           (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0 &&
           (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
}

std::wstring absoluteComparablePath(const std::wstring &path) {
    const DWORD needed = GetFullPathNameW(path.c_str(), 0, nullptr, nullptr);
    if (!needed) return {};
    std::vector<wchar_t> buffer(needed);
    if (!GetFullPathNameW(path.c_str(), needed, buffer.data(), nullptr)) return {};
    std::wstring result(buffer.data());
    while (result.size() > 3 &&
           (result.back() == L'\\' || result.back() == L'/'))
        result.pop_back();
    std::transform(result.begin(), result.end(), result.begin(),
                   [](wchar_t character) { return std::towlower(character); });
    return result;
}

bool pathsOverlap(const std::wstring &leftPath, const std::wstring &rightPath) {
    const std::wstring left = absoluteComparablePath(leftPath);
    const std::wstring right = absoluteComparablePath(rightPath);
    auto contains = [](const std::wstring &parent, const std::wstring &child) {
        if (parent == child) return true;
        if (child.size() <= parent.size() ||
            child.compare(0, parent.size(), parent) != 0)
            return false;
        return child[parent.size()] == L'\\' || child[parent.size()] == L'/';
    };
    return !left.empty() && !right.empty() &&
           (contains(left, right) || contains(right, left));
}


}  // namespace kiki::native::detail
