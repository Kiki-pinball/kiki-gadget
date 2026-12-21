#include "NearbyFolder.h"

#include <windows.h>
#include <knownfolders.h>
#include <shlobj.h>

#include <cwctype>
#include <filesystem>
#include <system_error>

namespace kiki::native::nearby {
namespace {

namespace fs = std::filesystem;

bool sameName(const fs::path &leaf, const wchar_t *expected) {
    const std::wstring name = leaf.wstring();
    std::size_t index = 0;
    for (; expected[index] && index < name.size(); ++index)
        if (std::towlower(name[index]) != std::towlower(expected[index]))
            return false;
    return !expected[index] && index == name.size();
}

}  // namespace

std::wstring folder(std::initializer_list<std::wstring> candidates) {
    for (const std::wstring &candidate : candidates) {
        if (candidate.empty()) continue;
        std::error_code ignored;
        const fs::path path(candidate);
        if (fs::is_directory(path, ignored)) return path.lexically_normal().wstring();
        if (fs::is_regular_file(path, ignored))
            return path.parent_path().lexically_normal().wstring();
    }
    return {};
}

std::wstring tableRootAboveRomRoot(const std::wstring &romRoot) {
    if (romRoot.empty()) return {};
    fs::path path = fs::path(romRoot).lexically_normal();
    if (!path.has_filename()) path = path.parent_path();  // trailing slash
    const fs::path images = path.parent_path();
    const fs::path kiki = images.parent_path();
    const fs::path table = kiki.parent_path();
    if (images.empty() || kiki.empty() || table.empty() ||
        !sameName(images.filename(), L"images") ||
        !sameName(kiki.filename(), L"kiki"))
        return {};
    return table.wstring();
}

std::wstring shellDownloadsFolder() {
    PWSTR path = nullptr;
    std::wstring result;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Downloads, 0, nullptr, &path)) &&
        path)
        result = path;
    CoTaskMemFree(path);
    return result;
}

}  // namespace kiki::native::nearby
