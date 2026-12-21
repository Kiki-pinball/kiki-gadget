#pragma once

#include "core/ProductEdition.h"
#include <windows.h>
#include <filesystem>
#include <sstream>
#include <string>
#include <vector>

namespace kiki::native::windows_app {
namespace fs = std::filesystem;

inline std::wstring versionField(const fs::path &file, const wchar_t *key) {
    DWORD ignored = 0;
    const DWORD size = GetFileVersionInfoSizeW(file.c_str(), &ignored);
    if (!size || size > 1024 * 1024) return {};
    std::vector<unsigned char> data(size);
    void *value = nullptr;
    UINT length = 0;
    const auto field = std::wstring(L"\\StringFileInfo\\040904b0\\") + key;
    if (!GetFileVersionInfoW(file.c_str(), 0, size, data.data()) ||
        !VerQueryValueW(data.data(), field.c_str(), &value, &length) || !value || !length ||
        static_cast<const wchar_t *>(value)[length - 1]) return {};
    return {static_cast<const wchar_t *>(value), length - 1};
}

// Read resources as data only. Never start a downloaded program to ask it
// which DLL it expects, or load its dependencies into the running host.
inline std::string engineBuild(const fs::path &path) {
    if (!path.is_absolute()) return {};
    HMODULE image = LoadLibraryExW(path.c_str(), nullptr,
        LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!image) return {};
    struct Release { HMODULE image; ~Release() { FreeLibrary(image); } } release{image};
    const auto resource = FindResourceW(image, MAKEINTRESOURCEW(27402), MAKEINTRESOURCEW(10));
    const auto size = resource ? SizeofResource(image, resource) : 0;
    if (!size || size > 1024) return {};
    const auto bytes = LoadResource(image, resource);
    const auto data = bytes ? static_cast<const char *>(LockResource(bytes)) : nullptr;
    if (!data) return {};
    std::istringstream input(std::string(data, size));
    std::string library, id, frontends, extra;
    int profiles = 0;
    if (!(input >> library >> id >> frontends >> profiles) || (input >> extra) ||
        library != KIKI_ENGINE_NAME || frontends != product::frontends || profiles <= 0 ||
        id.size() != 64 || id.find_first_not_of("0123456789abcdef") != id.npos) return {};
    return id;
}

// The on-disk name can be chosen by the browser or the player. A renamed
// target must still be the Full application of this edition. The journal
// separately binds the exact path and hashes of the old and new images.
inline bool applicationTarget(const fs::path &path) {
    if (!path.is_absolute() || path != path.lexically_normal()) return false;
    if (path.filename() == product::edition.wideApplication) return true;
    const auto leaf = path.filename().wstring();
    if (!product::edition.publicUpdates || _wcsicmp(path.extension().c_str(), L".exe") ||
        !_wcsicmp(leaf.c_str(), L"KikiUpdateHelper.exe") || leaf.find(L':') != leaf.npos) return false;
    const DWORD flags = GetFileAttributesW(path.c_str());
    return flags != INVALID_FILE_ATTRIBUTES && !(flags & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) &&
           versionField(path, L"OriginalFilename") == product::edition.wideApplication &&
           versionField(path, L"InternalName") == L"kiki-gadget";
}
} // namespace kiki::native::windows_app
