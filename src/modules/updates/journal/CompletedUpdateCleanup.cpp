#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "UpdateJournal.h"
#include "../../../core/ProductEdition.h"
#include "../../../core/SignedUpdateContract.h"
#include "../../../platform/windows/PortableEnvironment.h"
#include <filesystem>
#include <algorithm>

namespace kiki::native::update {
namespace fs = std::filesystem;
namespace {
bool ordinaryDirectoryChain(fs::path path) {
    while (!path.empty()) {
        const DWORD attributes = GetFileAttributesW(extendedLengthPath(path.wstring()).c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES) {
            const DWORD code = GetLastError();
            if (code != ERROR_FILE_NOT_FOUND && code != ERROR_PATH_NOT_FOUND) return false;
        } else if ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
                   !(attributes & FILE_ATTRIBUTE_DIRECTORY)) return false;
        const auto parent = path.parent_path();
        if (parent == path) break;
        path = parent;
    }
    return true;
}
bool absent(const std::wstring &path) {
    if (GetFileAttributesW(extendedLengthPath(path).c_str()) != INVALID_FILE_ATTRIBUTES) return false;
    const DWORD code = GetLastError();
    return code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND;
}
bool removeFile(const fs::path &path, std::wstring *error) {
    if (DeleteFileW(extendedLengthPath(path.wstring()).c_str()) || absent(path.wstring())) return true;
    if (error) *error = L"Temporary update file is still in use; cleanup will be retried: " + path.wstring();
    return false;
}
}

bool cleanupCompletedUpdate(const std::wstring &journalPath,
                             const std::wstring &applicationExecutable,
                             std::wstring *error) {
    if (error) error->clear();
    UpdateJournal journal;
    if (!readUpdateJournal(journalPath, &journal, nullptr)) return false;
    std::error_code ec;
    const auto executable = fs::absolute(fs::path(applicationExecutable), ec).lexically_normal();
    if (ec) return false;
    if (_wcsicmp(executable.c_str(), journal.applicationExecutable.c_str()) != 0) {
        // Setup can move the already-updated app. Only its identical payload
        // may clean the old transaction; all original target checks still apply.
        std::string currentHash;
        if (_wcsicmp(executable.filename().c_str(), kiki::product::edition.wideApplication) != 0 ||
            !sha256File(executable.wstring(), &currentHash, nullptr) ||
            std::none_of(journal.files.begin(), journal.files.end(), [&](const auto &file) {
                return file.component == "kiki-gadget" && file.payloadSha256 == currentHash;
            })) return false;
    }
    const fs::path pending(journal.pendingDirectory), backup(journal.backupDirectory);
    if (pending.filename().wstring().rfind(L"pending-", 0) != 0 ||
        backup.filename().wstring().rfind(L"backup-", 0) != 0 ||
        !ordinaryDirectoryChain(pending) || !ordinaryDirectoryChain(backup)) return false;
    for (const auto &file : journal.files) {
        std::string installed;
        if (!absent(file.source) || !sha256File(file.target, &installed, nullptr) ||
            installed != file.payloadSha256) return false;
        const auto old = backup / (wide(file.component) + L"--" + file.name);
        if (!absent(old.wstring()) &&
            (!sha256File(old.wstring(), &installed, nullptr) || installed != file.installedSha256))
            return false;
    }
    // The helper is a copy of the old application. Delete it first; a running
    // helper leaves the journal intact so the next pass can finish cleanup.
    if (!removeFile(pending / L"KikiUpdateHelper.exe", error)) return false;
    if (journal.paired()) {
        const auto retire = [&](const wchar_t *name, const std::string &expected) {
            const auto path = pending / name;
            std::string digest;
            return absent(path.wstring()) || (sha256File(path.wstring(), &digest, error) &&
                   digest == expected && removeFile(path, error));
        };
        if (!retire(supportArchive, journal.supportSha256) ||
            !retire(supportEnvelope, journal.feedSha256)) return false;
    }
    for (const auto &file : journal.files)
        if (!removeFile(backup / (wide(file.component) + L"--" + file.name), error)) return false;
    RemoveDirectoryW(extendedLengthPath(backup.wstring()).c_str());
    const auto notes = pending / L"release-notes.txt";
    if (!absent(notes.wstring()) && !MoveFileExW(notes.c_str(),
            (pending.parent_path() / L"last-release-notes.txt").c_str(),
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        if (error) *error = L"Update release notes could not be saved; cleanup will be retried.";
        return false;
    }
    if (!removeFile(pending / L"helper-attempts.txt", error) ||
        !removeFile(pending / L"update-helper.log", error) ||
        !removeFile(journalPath, error)) return false;
    // Never recursively remove a staging directory: leave unrelated files alone.
    RemoveDirectoryW(extendedLengthPath(pending.wstring()).c_str());
    return true;
}

}  // namespace kiki::native::update
