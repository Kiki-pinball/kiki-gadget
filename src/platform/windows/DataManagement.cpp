#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "DataManagement.h"
#include "PortableEnvironment.h"
#include "../../core/ProductEdition.h"
#include <tlhelp32.h>
#include <cwchar>
#include <filesystem>

namespace kiki::native::data_management {
namespace fs = std::filesystem;

bool isVpxProcessName(const std::wstring &name) {
    return name.size() >= 12 && _wcsnicmp(name.c_str(), L"vpinball", 8) == 0 &&
           _wcsicmp(name.c_str() + name.size() - 4, L".exe") == 0;
}

bool isDataWriterProcessName(const std::wstring &name) {
    return isVpxProcessName(name) || _wcsicmp(name.c_str(), kiki::product::edition.wideApplication) == 0 ||
           _wcsicmp(name.c_str(), L"kiki.exe") == 0;
}

namespace {
template<class Matches>
bool otherProcessRunning(Matches matches, std::wstring *error) {
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        if (error) *error = L"Windows could not check whether another game or Gadget is running.";
        return true;
    }
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    BOOL found = Process32FirstW(snapshot, &entry);
    bool blocked = false;
    while (found) {
        if (entry.th32ProcessID != GetCurrentProcessId() && matches(entry.szExeFile)) {
            if (error) *error = L"Close Visual Pinball and any other Gadget windows before clearing saved data. Still running: " + std::wstring(entry.szExeFile);
            blocked = true;
            break;
        }
        found = Process32NextW(snapshot, &entry);
    }
    if (!blocked && GetLastError() != ERROR_NO_MORE_FILES) {
        if (error) *error = L"Windows could not finish checking running applications. Saved data has not been cleared.";
        blocked = true;
    }
    CloseHandle(snapshot);
    return blocked;
}
}  // namespace

bool vpxRunning() {
    return otherProcessRunning(isVpxProcessName, nullptr);
}

bool otherDataWriterRunning(std::wstring *error) {
    wchar_t executable[32768]{};
    GetModuleFileNameW(nullptr, executable, 32768);
    const auto ownName = fs::path(executable).filename().wstring();
    return otherProcessRunning([&](const std::wstring &name) {
        return isDataWriterProcessName(name) || _wcsicmp(ownName.c_str(), name.c_str()) == 0;
    }, error);
}

bool validateDataDirectory(const std::wstring &target,
                           const std::wstring &expectedRoot,
                           std::wstring *error) {
    const auto reject = [&](const wchar_t *message) {
        if (error) *error = message;
        return false;
    };
    const fs::path path = fs::path(target).lexically_normal();
    const fs::path expected = fs::path(expectedRoot).lexically_normal();
    if (target.empty() || expectedRoot.empty() || !path.is_absolute() ||
        !expected.is_absolute() || _wcsicmp(path.c_str(), expected.c_str()) != 0 ||
        _wcsicmp(path.filename().c_str(), L"KikiData") != 0 ||
        _wcsicmp(path.parent_path().filename().c_str(), L"Kiki") != 0)
        return reject(L"The selected folder is not Kiki's central data folder. Nothing was deleted.");

    wchar_t executable[32768]{};
    GetModuleFileNameW(nullptr, executable, 32768);
    const std::wstring prefix = path.wstring() + L"\\";
    if (_wcsnicmp(executable, prefix.c_str(), prefix.size()) == 0)
        return reject(L"Gadget is installed inside the data folder. Move the application outside KikiData before clearing saved data.");

    // Refuse redirected roots/ancestors. Child links are removed as links by
    // removeDirectoryTree, never traversed into a table or another folder.
    for (auto ancestor = path; !ancestor.empty();) {
        const auto native = extendedLengthPath(ancestor.wstring());
        const DWORD attributes = GetFileAttributesW(native.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES) {
            const DWORD code = GetLastError();
            if (code != ERROR_FILE_NOT_FOUND && code != ERROR_PATH_NOT_FOUND)
                return reject(L"Windows could not inspect the data folder. Nothing was deleted.");
        } else if ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
                   !(attributes & FILE_ATTRIBUTE_DIRECTORY)) {
            return reject(L"The data folder or one of its parent folders is redirected or is not a directory. Nothing was deleted.");
        }
        const auto parent = ancestor.parent_path();
        if (parent == ancestor) break;
        ancestor = parent;
    }
    return true;
}

bool clearDataDirectory(const std::wstring &target,
                        const std::wstring &expectedRoot,
                        std::wstring *error) {
    if (!validateDataDirectory(target, expectedRoot, error)) return false;
    removeDirectoryTree(target);
    const DWORD attributes = GetFileAttributesW(extendedLengthPath(target).c_str());
    const DWORD code = GetLastError();
    if (attributes == INVALID_FILE_ATTRIBUTES &&
        (code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND)) return true;
    if (error) *error = L"Some saved data could not be deleted, possibly because another application is using it. The reset is incomplete. Close games and other Gadget windows, then try again.\r\n\r\n" + target;
    return false;
}

}  // namespace kiki::native::data_management
