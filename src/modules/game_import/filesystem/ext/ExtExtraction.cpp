#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "ExtDetail.h"

#include "../../../../platform/windows/PortableEnvironment.h"

#include <algorithm>
#include <cwctype>
#include <set>

namespace kiki::native::ext::detail {
namespace {

bool validName(const std::string &name, std::wstring *wideName) {
    if (name.empty() || name == "." || name == "..") return false;
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                            name.data(), name.size(), nullptr, 0);
    if (length <= 0) return false;
    wideName->assign(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, name.data(), name.size(),
                        wideName->data(), length);
    static constexpr wchar_t forbidden[] = L"<>:\"/\\|?*";
    if (wideName->find_first_of(forbidden) != std::wstring::npos ||
        wideName->back() == L'.' || wideName->back() == L' ')
        return false;
    if (!std::none_of(wideName->begin(), wideName->end(),
                      [](wchar_t character) { return character < 32; }))
        return false;
    std::wstring base = wideName->substr(0, wideName->find(L'.'));
    std::transform(base.begin(), base.end(), base.begin(),
                   [](wchar_t character) { return std::towupper(character); });
    static const std::set<std::wstring> reserved{
        L"CON", L"PRN", L"AUX", L"NUL", L"COM1", L"COM2", L"COM3",
        L"COM4", L"COM5", L"COM6", L"COM7", L"COM8", L"COM9",
        L"LPT1", L"LPT2", L"LPT3", L"LPT4", L"LPT5", L"LPT6",
        L"LPT7", L"LPT8", L"LPT9"};
    return reserved.find(base) == reserved.end();
}

bool ensureDirectory(const std::wstring &path, std::wstring *error) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES)
        return (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    if (CreateDirectoryW(path.c_str(), nullptr)) return true;
    setError(error, L"Cannot create extraction directory " +
                        displayPath(path) + L": " +
                        windowsError(GetLastError()));
    return false;
}

}  // namespace

bool createCaseSensitiveExtractionDestination(const std::wstring &path,
                                               std::wstring *error) {
    if (!CreateDirectoryW(path.c_str(), nullptr)) {
        setError(error, L"Cannot create the ext extraction destination: " +
                            windowsError(GetLastError()));
        return false;
    }
    HANDLE directory = CreateFileW(
        path.c_str(), FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    FILE_CASE_SENSITIVE_INFO caseSensitivity{FILE_CS_FLAG_CASE_SENSITIVE_DIR};
    const bool enabled = directory != INVALID_HANDLE_VALUE &&
        SetFileInformationByHandle(directory, FileCaseSensitiveInfo,
                                   &caseSensitivity, sizeof(caseSensitivity));
    const DWORD failure = enabled ? ERROR_SUCCESS : GetLastError();
    if (directory != INVALID_HANDLE_VALUE) CloseHandle(directory);
    if (enabled) return true;
    RemoveDirectoryW(path.c_str());
    setError(error,
             caseSensitiveDestinationGuidance(failure, displayPath(path)));
    return false;
}

bool extractDirectory(const FileSystem &fileSystem, std::uint32_t inode,
                      const std::wstring &destination, ExtractStats *stats,
                      std::set<std::uint32_t> *ancestors, unsigned depth,
                      std::wstring *error,
                      const ExtractProgress &progress) {
    if (depth > 256 || !ancestors->insert(inode).second) {
        setError(error, L"The ext directory graph cycles or is too deep.");
        return false;
    }
    std::vector<DirEntry> entries;
    if (!fileSystem.directory(inode, &entries, error)) return false;
    for (const DirEntry &entry : entries) {
        std::wstring name;
        if (!validName(entry.name, &name)) {
            setError(
                error,
                L"An ext filename cannot be represented safely on Windows.");
            return false;
        }
        const std::wstring target = joinPath(destination, name);
        std::uint16_t mode = 0;
        std::uint64_t size = 0;
        if (!fileSystem.stat(entry.inode, &mode, &size, error)) return false;
        const std::uint16_t kind = mode & 0xf000;
        if (kind == 0x4000) {
            if (!ensureDirectory(target, error)) return false;
            ++stats->directories;
            if (!extractDirectory(fileSystem, entry.inode, target, stats,
                                  ancestors, depth + 1, error, progress))
                return false;
        } else if (kind == 0x8000) {
            if (progress && !progress(target, *stats)) {
                setError(error, L"File extraction was cancelled.");
                return false;
            }
            const std::wstring partial = target + L".kiki-partial";
            HANDLE output = CreateFileW(partial.c_str(), GENERIC_WRITE, 0,
                                        nullptr, CREATE_NEW,
                                        FILE_ATTRIBUTE_NORMAL, nullptr);
            if (output == INVALID_HANDLE_VALUE) {
                setError(error, L"Cannot create extracted file " +
                                    displayPath(target) + L": " +
                                    windowsError(GetLastError()));
                return false;
            }
            std::uint64_t written = 0;
            const bool streamed =
                fileSystem.streamFile(entry.inode, output, &written, error);
            FlushFileBuffers(output);
            CloseHandle(output);
            if (!streamed || !MoveFileExW(partial.c_str(), target.c_str(),
                                          MOVEFILE_WRITE_THROUGH)) {
                DeleteFileW(partial.c_str());
                if (streamed)
                    setError(error, L"Cannot publish extracted file " +
                                        displayPath(target) + L": " +
                                        windowsError(GetLastError()));
                return false;
            }
            ++stats->files;
            stats->bytes += written;
            if (progress && !progress(target, *stats)) {
                setError(error, L"File extraction was cancelled.");
                return false;
            }
        } else if (kind == 0xa000) {
            std::vector<std::uint8_t> link;
            if (!fileSystem.readLink(entry.inode, &link, error)) return false;
            const std::wstring marker = target + L".kiki-symlink";
            HANDLE output = CreateFileW(marker.c_str(), GENERIC_WRITE, 0,
                                        nullptr, CREATE_NEW,
                                        FILE_ATTRIBUTE_HIDDEN, nullptr);
            if (output == INVALID_HANDLE_VALUE) {
                setError(error, L"Cannot stage extracted symlink " +
                                    displayPath(target) + L": " +
                                    windowsError(GetLastError()));
                return false;
            }
            DWORD written = 0;
            const bool saved = WriteFile(
                output, link.data(), static_cast<DWORD>(link.size()), &written,
                nullptr) && written == link.size();
            CloseHandle(output);
            if (!saved) {
                setError(error, L"Cannot write extracted symlink " +
                                    displayPath(target) + L".");
                return false;
            }
            ++stats->symlinks;
            if (progress && !progress(target, *stats)) {
                setError(error, L"File extraction was cancelled.");
                return false;
            }
        }
    }
    ancestors->erase(inode);
    return true;
}

bool extractOpened(FileSystem *fileSystem, std::string_view guestPath,
                   const std::wstring &destination, ExtractStats *stats,
                   std::wstring *error) {
    if (!stats || destination.empty()) {
        setError(error,
                 L"The ext extraction destination must not already exist.");
        return false;
    }
    const std::wstring native = extendedLengthPath(destination);
    if (GetFileAttributesW(native.c_str()) != INVALID_FILE_ATTRIBUTES) {
        setError(error,
                 L"The ext extraction destination must not already exist.");
        return false;
    }
    std::uint32_t inode = 0;
    std::uint16_t mode = 0;
    std::uint64_t size = 0;
    if (!fileSystem->resolve(guestPath, &inode, error) ||
        !fileSystem->stat(inode, &mode, &size, error) ||
        (mode & 0xf000) != 0x4000) {
        if (error && error->empty())
            *error = L"The ext extraction path is not a directory.";
        return false;
    }
    if (!createCaseSensitiveExtractionDestination(native, error))
        return false;
    *stats = {};
    stats->directories = 1;
    std::set<std::uint32_t> ancestors;
    return extractDirectory(*fileSystem, inode, native, stats, &ancestors, 0,
                            error, {});
}

}  // namespace kiki::native::ext::detail
