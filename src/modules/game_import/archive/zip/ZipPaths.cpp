#include "ZipDetail.h"

#include <algorithm>
#include <cwctype>
#include <filesystem>

namespace fs = std::filesystem;

namespace kiki::native::zip::detail {
namespace {

bool reservedWindowsName(std::wstring value) {
    const std::size_t dot = value.find(L'.');
    if (dot != std::wstring::npos) value.resize(dot);
    std::transform(value.begin(), value.end(), value.begin(),
                   [](wchar_t character) { return std::towupper(character); });
    if (value == L"CON" || value == L"PRN" || value == L"AUX" ||
        value == L"NUL")
        return true;
    return value.size() == 4 &&
           (value.rfind(L"COM", 0) == 0 || value.rfind(L"LPT", 0) == 0) &&
           value[3] >= L'1' && value[3] <= L'9';
}

}  // namespace

bool safeMemberPath(const std::wstring &destination, const std::string &name,
                    std::wstring *path, bool *directory,
                    std::wstring *error) {
    if (!path || !directory || name.empty() ||
        name.find('\0') != std::string::npos) {
        setError(error, L"A ZIP member has an empty or invalid name.");
        return false;
    }
    std::string normalized = name;
    std::replace(normalized.begin(), normalized.end(), '\\', '/');
    *directory = normalized.back() == '/';
    if (normalized.front() == '/' ||
        (normalized.size() > 1 && normalized[1] == ':')) {
        setError(error, L"A ZIP member uses an absolute path.");
        return false;
    }
    fs::path output = io::path(destination);
    std::size_t cursor = 0;
    bool added = false;
    while (cursor < normalized.size()) {
        const std::size_t slash = normalized.find('/', cursor);
        const std::string raw = normalized.substr(
            cursor, slash == std::string::npos ? std::string::npos
                                                : slash - cursor);
        cursor = slash == std::string::npos ? normalized.size() : slash + 1;
        if (raw.empty()) continue;
        const std::wstring part = wide(raw);
        if (part.empty() || part == L"." || part == L".." ||
            part.back() == L'.' || part.back() == L' ' ||
            part.find_first_of(L"<>:\"|?*") != std::wstring::npos ||
            std::any_of(part.begin(), part.end(),
                        [](wchar_t character) { return character < 32; }) ||
            reservedWindowsName(part)) {
            setError(error, L"A ZIP member path is unsafe on Windows.");
            return false;
        }
        output /= io::path(part);
        added = true;
    }
    if (!added) {
        setError(error, L"A ZIP member does not name a file or directory.");
        return false;
    }
    *path = io::name(output);
    return true;
}

}  // namespace kiki::native::zip::detail
