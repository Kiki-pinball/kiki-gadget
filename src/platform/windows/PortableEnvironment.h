#pragma once

#include <windows.h>
#include "../../modules/runtime/launch/LaunchSettings.h"

#include <mutex>
#include <string>

namespace kiki::native {

struct PortablePaths {
    std::wstring executable;
    std::wstring applicationDirectory;
    std::wstring dataRoot;
    std::wstring configDirectory;
    std::wstring logDirectory;
    std::wstring cacheDirectory;
    std::wstring backupDirectory;
    std::wstring updateDirectory;
    std::wstring configFile;
    std::wstring sessionLog;
};

bool initializePortablePaths(PortablePaths *paths, std::wstring *error);
bool loadLaunchSettings(const PortablePaths &paths, LaunchSettings *settings,
                        std::wstring *error);
bool saveLaunchSettings(const PortablePaths &paths,
                        const LaunchSettings &settings, std::wstring *error);

class SessionLog {
public:
    SessionLog() = default;
    ~SessionLog();

    SessionLog(const SessionLog &) = delete;
    SessionLog &operator=(const SessionLog &) = delete;

    bool open(const std::wstring &path, std::wstring *error);
    void write(const std::wstring &message);
    const std::wstring &path() const { return path_; }

private:
    HANDLE file_ = INVALID_HANDLE_VALUE;
    std::wstring path_;
    std::mutex mutex_;
};

std::wstring windowsError(DWORD code);
std::wstring directoryOf(const std::wstring &path);
std::wstring joinPath(const std::wstring &directory,
                      const std::wstring &name);
bool regularFile(const std::wstring &path);
bool directoryExists(const std::wstring &path);
std::string utf8(const std::wstring &text);
std::wstring wide(const std::string &text);

// GetFullPathNameW preserves the server and share on MinGW. An empty result
// means the input could not be made absolute.
std::wstring absoluteWindowsPath(const std::wstring &path);
std::wstring resolvedWindowsPath(const std::wstring &path);

// Absolute, extended-length ("\\?\") spelling of a Windows path. Win32 file
// APIs accept it past MAX_PATH even when the process or the machine has
// long-path support disabled, which is the Windows default. An already
// prefixed path is returned unchanged. Hand the result only to Win32 calls or
// to std::filesystem operations that forward it verbatim (exists,
// create_directories, rename). Do not rely on std::filesystem for path
// algebra (absolute, lexically_normal, lexically_relative mangle the prefix),
// for directory iteration (MinGW cannot open a directory past MAX_PATH even
// with the prefix and silently returns the wrong listing), or for remove_all
// (it hangs on deep trees without long-path support); use Win32 traversal.
std::wstring extendedLengthPath(const std::wstring &path);

// The ordinary spelling of a path that may carry the extended-length prefix,
// for progress reports and messages shown to people.
std::wstring displayPath(const std::wstring &path);

// Removes a directory tree, or a single file, through extended-length Win32
// calls without following reparse points. Returns true when nothing remains
// at the path; an empty path is refused.
bool removeDirectoryTree(const std::wstring &path);

}  // namespace kiki::native
