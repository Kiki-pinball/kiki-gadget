#pragma once

#include "VpxSetupDetail.h"
#include "modules/game_import/archive/zip/Zip.h"
#include "platform/windows/PortableEnvironment.h"

#include <windows.h>

namespace kiki::native::visual_pinball_update {
namespace fs = std::filesystem;

// The staged files and originals live on the installation volume. Only files
// actually changed by this update participate in rollback.
class InstallationChanges {
    struct Change { fs::path file, original; };
    fs::path backup_;
    std::vector<Change> published_;
    std::vector<fs::path> directories_;

    template<class Operation>
    static DWORD retry(Operation operation) {
        const auto start = GetTickCount64();
        while (!operation()) {
            const auto code = GetLastError();
            if ((code != ERROR_ACCESS_DENIED && code != ERROR_SHARING_VIOLATION &&
                 code != ERROR_LOCK_VIOLATION) || GetTickCount64() - start >= 2000)
                return code;
            Sleep(50);
        }
        return ERROR_SUCCESS;
    }

    static bool fail(std::wstring &error, const wchar_t *action, const fs::path &path, DWORD code) {
        error = std::wstring(L"Cannot ") + action + L" " + path.wstring() +
                L". Windows error " + std::to_wstring(code) + L": " + windowsError(code);
        return false;
    }

    bool ensureParents(fs::path directory, const fs::path &relative, bool track,
                       std::wstring &error) {
        for (const auto &part : relative.parent_path()) {
            directory /= part;
            const auto code = retry([&] { return CreateDirectoryW(directory.c_str(), nullptr); });
            if (code == ERROR_ALREADY_EXISTS) continue;
            if (code) return fail(error, L"create folder", directory, code);
            if (track) directories_.push_back(directory);
        }
        return true;
    }

public:
    bool begin(const fs::path &root, std::size_t count, std::wstring &error) {
        published_.reserve(count);
        const auto directory = root / (L".kiki-vpx-rollback-" +
            std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
        const auto code = retry([&] { return CreateDirectoryW(directory.c_str(), nullptr); });
        if (code) return fail(error, L"create rollback folder", directory, code);
        backup_ = directory;
        return true;
    }

    bool publish(const fs::path &source, const fs::path &relative,
                 const fs::path &root, std::wstring &error) {
        const auto destination = root / relative;
        Change change{destination, {}};
        DWORD code = retry([&] {
            return GetFileAttributesW(destination.c_str()) != INVALID_FILE_ATTRIBUTES;
        });
        if (code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND) {
            if (code == ERROR_PATH_NOT_FOUND && !ensureParents(root, relative, true, error))
                return false;
            code = retry([&] {
                return MoveFileExW(source.c_str(), destination.c_str(), MOVEFILE_WRITE_THROUGH);
            });
            if (code) return fail(error, L"install", destination, code);
        } else {
            if (code) return fail(error, L"inspect", destination, code);
            if (vpxsetup::detail::equalFiles(source, destination)) return true;
            change.original = backup_ / relative;
            if (!ensureParents(backup_, relative, false, error))
                return false;
            code = retry([&] {
                return ReplaceFileW(destination.c_str(), source.c_str(), change.original.c_str(),
                                    0, nullptr, nullptr);
            });
            if (code) {
                // Windows can move the original to the backup and then fail
                // to rename the replacement. Restore that file too.
                if (code == ERROR_UNABLE_TO_MOVE_REPLACEMENT_2)
                    published_.push_back(std::move(change));
                return fail(error, L"replace", destination, code);
            }
        }
        published_.push_back(std::move(change));
        return true;
    }

    bool rollback(std::wstring *error) {
        bool restored = true;
        for (auto it = published_.rbegin(); it != published_.rend(); ++it) {
            if (it->original.empty()) {
                const auto code = retry([&] { return DeleteFileW(it->file.c_str()); });
                if (code && code != ERROR_FILE_NOT_FOUND) restored = false;
            } else if (retry([&] {
                return MoveFileExW(it->original.c_str(), it->file.c_str(),
                                   MOVEFILE_WRITE_THROUGH | MOVEFILE_REPLACE_EXISTING);
            })) {
                restored = false;
            }
        }
        for (auto it = directories_.rbegin(); it != directories_.rend(); ++it)
            RemoveDirectoryW(it->c_str()); // Never remove unrelated contents.
        if (restored) zip::removeExtractedTree(backup_.wstring());
        else if (error) *error += L" Recovery is incomplete. Retained rollback folder: " + backup_.wstring();
        backup_.clear();
        return restored;
    }

    void commit() {
        zip::removeExtractedTree(backup_.wstring());
        backup_.clear();
    }

    ~InstallationChanges() {
        if (!backup_.empty()) rollback(nullptr);
    }
};

}  // namespace kiki::native::visual_pinball_update
