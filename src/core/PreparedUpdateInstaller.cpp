#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "PreparedUpdateInstaller.h"

#include "SignedUpdateContract.h"

#include <windows.h>

#include <algorithm>
#include <filesystem>
#include <set>

namespace kiki::native::update {
namespace {

void setError(std::wstring *out, const std::wstring &message) {
    if (out) *out = message;
}

std::wstring directoryOf(const std::wstring &path) {
    const size_t separator = path.find_last_of(L"\\/");
    return separator == std::wstring::npos ? L"." : path.substr(0, separator);
}

std::wstring join(const std::wstring &directory, const std::wstring &name) {
    return directory +
        (!directory.empty() && directory.back() != L'\\' &&
                 directory.back() != L'/'
             ? L"\\"
             : L"") +
        name;
}

bool fileExists(const std::wstring &path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES &&
        !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

bool directoryExists(const std::wstring &path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES &&
        (attributes & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring winError(DWORD code) {
    wchar_t *buffer = nullptr;
    const DWORD length = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
            FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, code, 0, reinterpret_cast<wchar_t *>(&buffer), 0, nullptr);
    std::wstring message = length && buffer ? std::wstring(buffer, length)
                                             : std::to_wstring(code);
    if (buffer) LocalFree(buffer);
    while (!message.empty() &&
           (message.back() == L'\r' || message.back() == L'\n' ||
            message.back() == L' '))
        message.pop_back();
    return message;
}

bool move(const std::wstring &source, const std::wstring &target,
          std::wstring *error) {
    if (MoveFileExW(source.c_str(), target.c_str(), MOVEFILE_WRITE_THROUGH))
        return true;
    DWORD code = GetLastError();
    if (code == ERROR_NOT_SAME_DEVICE) {
        // AppData and the installation may be on different volumes. Copy to
        // a reserved sibling first so an incomplete copy is never published
        // as the executable (or as the rollback copy).
        wchar_t temporary[MAX_PATH]{};
        if (GetTempFileNameW(directoryOf(target).c_str(), L"kku", 0, temporary)) {
            bool published = false;
            if (CopyFileW(source.c_str(), temporary, FALSE)) {
                std::string originalHash;
                std::string copiedHash;
                if (sha256File(source, &originalHash, nullptr) &&
                    sha256File(temporary, &copiedHash, nullptr) &&
                    originalHash == copiedHash) {
                    published = MoveFileExW(temporary, target.c_str(),
                                           MOVEFILE_WRITE_THROUGH) != FALSE;
                    code = published ? ERROR_SUCCESS : GetLastError();
                } else {
                    code = ERROR_CRC;
                }
            } else {
                code = GetLastError();
            }
            if (published) {
                if (DeleteFileW(source.c_str())) return true;
                code = GetLastError();
                // Preserve move semantics: a locked source is a failure, not
                // a successful move that leaves two transaction participants.
                if (!DeleteFileW(target.c_str())) {
                    setError(error, L"Cannot remove " + source + L": " +
                        winError(code) + L". Copied file retained at " + target);
                    return false;
                }
            }
            DeleteFileW(temporary);
        } else {
            code = GetLastError();
        }
    }
    setError(error, L"Cannot move " + source + L" to " + target + L": " +
                        winError(code));
    return false;
}

std::wstring backupPath(const PreparedFile &file,
                        const std::wstring &backupDirectory) {
    const std::wstring component(file.component.begin(), file.component.end());
    return join(backupDirectory, component + L"--" + file.name);
}

bool restore(const std::vector<PreparedFile> &changed,
             const std::wstring &backupDirectory, std::wstring *detail) {
    std::wstring failures;
    for (auto item = changed.rbegin(); item != changed.rend(); ++item) {
        const std::wstring backup = backupPath(*item, backupDirectory);
        if (fileExists(item->target) && !DeleteFileW(item->target.c_str())) {
            if (!failures.empty()) failures += L"; ";
            failures += L"cannot remove " + item->target;
        }
        std::wstring ignored;
        if (fileExists(backup) && !move(backup, item->target, &ignored)) {
            if (!failures.empty()) failures += L"; ";
            failures += ignored;
        }
    }
    if (detail) *detail = failures;
    return failures.empty();
}

// The journal retries a failed update with the same backup path, and a
// leftover directory would fail the fresh-backup check on every retry.
// RemoveDirectoryW only deletes an empty directory, so backups that could
// not be restored stay available for recovery.
std::wstring restoreAndDiscardBackup(const std::vector<PreparedFile> &changed,
                                     const std::wstring &backupDirectory) {
    std::wstring failures;
    restore(changed, backupDirectory, &failures);
    RemoveDirectoryW(backupDirectory.c_str());
    return failures;
}

}  // namespace

bool applyPreparedUpdate(const std::vector<PreparedFile> &files,
                         const std::wstring &backupDirectory,
                         std::wstring *error) {
    if (files.empty() || backupDirectory.empty() ||
        directoryExists(backupDirectory) || fileExists(backupDirectory) ||
        !CreateDirectoryW(backupDirectory.c_str(), nullptr)) {
        setError(error, L"Cannot create a fresh update backup directory.");
        return false;
    }
    std::set<std::wstring> targets;
    for (const PreparedFile &file : files) {
        if (file.component.empty() || file.name.empty() ||
            file.name.find_first_of(L"\\/") != std::wstring::npos ||
            file.source.empty() || file.target.empty() ||
            !targets.insert(file.target).second ||
            directoryOf(file.target).empty()) {
            RemoveDirectoryW(backupDirectory.c_str());
            setError(error, L"A prepared update record is unsafe or duplicated.");
            return false;
        }
    }

    std::vector<PreparedFile> changed;
    for (const PreparedFile &file : files) {
        std::string installed;
        std::string payload;
        std::wstring verificationError;
        if (!fileExists(file.source) || !fileExists(file.target) ||
            !sha256File(file.target, &installed, &verificationError) ||
            installed != file.installedSha256 ||
            !sha256File(file.source, &payload, &verificationError) ||
            payload != file.payloadSha256) {
            const std::wstring rollback =
                restoreAndDiscardBackup(changed, backupDirectory);
            setError(error, L"Update verification changed before install" +
                                (verificationError.empty()
                                     ? std::wstring()
                                     : L": " + verificationError) +
                                (rollback.empty() ? std::wstring()
                                                  : L". Rollback: " + rollback));
            return false;
        }
        const std::wstring backup = backupPath(file, backupDirectory);
        std::wstring moveError;
        if (!move(file.target, backup, &moveError)) {
            const std::wstring rollback =
                restoreAndDiscardBackup(changed, backupDirectory);
            setError(error, moveError +
                                (rollback.empty() ? std::wstring()
                                                  : L". Rollback: " + rollback));
            return false;
        }
        changed.push_back(file);
        if (!move(file.source, file.target, &moveError)) {
            const std::wstring rollback =
                restoreAndDiscardBackup(changed, backupDirectory);
            setError(error, moveError +
                                (rollback.empty() ? std::wstring()
                                                  : L". Rollback: " + rollback));
            return false;
        }
    }
    std::error_code cleanupError;
    std::filesystem::remove_all(backupDirectory, cleanupError);
    if (cleanupError) {
        for (const PreparedFile &file : files) {
            const std::wstring rollback = backupPath(file, backupDirectory);
            if (fileExists(rollback))
                MoveFileExW(rollback.c_str(), nullptr,
                            MOVEFILE_DELAY_UNTIL_REBOOT);
        }
        RemoveDirectoryW(backupDirectory.c_str());
    }
    if (error) error->clear();
    return true;
}

}  // namespace kiki::native::update
