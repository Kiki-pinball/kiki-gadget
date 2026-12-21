#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "PortableDirectory.h"
#include "CentralDataRoot.h"

#include <array>
#include <vector>

namespace kiki::native {
namespace {

bool ensureDirectory(const std::wstring &path, std::wstring *error) {
    if (directoryExists(path)) return true;
    const std::wstring parent = directoryOf(path);
    if (parent != path && !directoryExists(parent) &&
        !ensureDirectory(parent, error))
        return false;
    if (CreateDirectoryW(path.c_str(), nullptr) ||
        GetLastError() == ERROR_ALREADY_EXISTS)
        return directoryExists(path);
    if (error)
        *error = L"Cannot create portable data directory " + path + L": " +
                 windowsError(GetLastError());
    return false;
}

std::wstring executablePath() {
    std::vector<wchar_t> buffer(32768);
    const DWORD length = GetModuleFileNameW(
        nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (!length || length >= buffer.size()) return {};
    return std::wstring(buffer.data(), length);
}

std::wstring timestamp() {
    SYSTEMTIME time{};
    GetLocalTime(&time);
    wchar_t buffer[64]{};
    swprintf_s(buffer, L"%04u%02u%02u-%02u%02u%02u-%lu", time.wYear,
               time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond,
               static_cast<unsigned long>(GetCurrentProcessId()));
    return buffer;
}

bool verifyWritable(const std::wstring &directory, std::wstring *error) {
    const std::wstring probe = joinPath(
        directory, L".kiki-write-probe-" + std::to_wstring(GetCurrentProcessId()));
    HANDLE file = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, nullptr,
                              CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        if (error)
            *error = L"Kiki's data directory is not writable: " +
                     directory + L" (" + windowsError(GetLastError()) + L")";
        return false;
    }
    CloseHandle(file);
    DeleteFileW(probe.c_str());
    return true;
}

std::wstring readIni(const PortablePaths &paths, const wchar_t *key,
                     const std::wstring &fallback) {
    std::vector<wchar_t> buffer(32768);
    const DWORD length = GetPrivateProfileStringW(
        L"launch", key, fallback.c_str(), buffer.data(),
        static_cast<DWORD>(buffer.size()), paths.configFile.c_str());
    return std::wstring(buffer.data(), length);
}

bool writeIni(const PortablePaths &paths, const wchar_t *key,
              const std::wstring &value, std::wstring *error) {
    // Each profile write can rewrite the entire INI. An absent key still
    // needs writing, including for explicit empty values that clear defaults.
    if (value.size() < 32767 && readIni(paths, key, value.empty() ? L"missing" : L"") == value)
        return true;
    if (WritePrivateProfileStringW(L"launch", key, value.c_str(),
                                   paths.configFile.c_str()))
        return true;
    if (error)
        *error = L"Cannot save portable configuration: " +
                 windowsError(GetLastError());
    return false;
}

}  // namespace

bool initializePortablePaths(PortablePaths *paths, std::wstring *error) {
    return initializePathsInDirectory(paths, centralDataRoot(), error);
}

bool initializePathsInDirectory(PortablePaths *paths, const std::wstring& directory,
                                std::wstring *error) {
    if (!paths) return false;
    *paths = {};
    paths->executable = executablePath();
    if (paths->executable.empty()) {
        if (error) *error = L"Windows could not determine the Kiki executable path.";
        return false;
    }
    paths->applicationDirectory = directoryOf(paths->executable);
    paths->dataRoot = directory;
    if (paths->dataRoot.empty()) {
        if (error) *error = L"Windows could not determine the Kiki data directory.";
        return false;
    }
    paths->configDirectory = joinPath(paths->dataRoot, L"config");
    paths->logDirectory = joinPath(paths->dataRoot, L"logs");
    paths->cacheDirectory = joinPath(paths->dataRoot, L"cache");
    paths->backupDirectory = joinPath(paths->dataRoot, L"backups");
    paths->updateDirectory = joinPath(paths->dataRoot, L"updates");
    const std::array<std::wstring, 6> directories{
        paths->dataRoot,       paths->configDirectory, paths->logDirectory,
        paths->cacheDirectory, paths->backupDirectory, paths->updateDirectory};
    for (const std::wstring &directory : directories)
        if (!ensureDirectory(directory, error)) return false;
    if (!verifyWritable(paths->dataRoot, error)) return false;

    paths->configFile = joinPath(paths->configDirectory, L"kiki.ini");
    paths->sessionLog =
        joinPath(paths->logDirectory, L"kiki-" + timestamp() + L".log");
    return true;
}

bool loadLaunchSettings(const PortablePaths &paths, LaunchSettings *settings,
                        std::wstring *error) {
    if (!settings) return false;
    settings->gamePath = readIni(paths, L"game", settings->gamePath);
    settings->sysrootPath = readIni(paths, L"sysroot", settings->sysrootPath);
    settings->statePath = readIni(paths, L"state", settings->statePath);
    settings->profileId = readIni(paths, L"profile", settings->profileId);
    settings->runtimePath = readIni(paths, L"runtime", settings->runtimePath);
    settings->openH264Path = readIni(paths, L"openh264", settings->openH264Path);
    settings->videoDecode = readIni(paths, L"video_decode", L"1") != L"0";
    settings->debugLogs = readIni(paths, L"debug_logs", L"0") == L"1";
    if (error) error->clear();
    return true;
}

bool saveLaunchSettings(const PortablePaths &paths,
                        const LaunchSettings &settings, std::wstring *error) {
    return writeIni(paths, L"game", settings.gamePath, error) &&
           writeIni(paths, L"sysroot", settings.sysrootPath, error) &&
           writeIni(paths, L"state", settings.statePath, error) &&
           writeIni(paths, L"profile", settings.profileId, error) &&
           writeIni(paths, L"runtime", settings.runtimePath, error) &&
           writeIni(paths, L"openh264", settings.openH264Path, error) &&
           writeIni(paths, L"video_decode", settings.videoDecode ? L"1" : L"0",
                    error) &&
           writeIni(paths, L"debug_logs", settings.debugLogs ? L"1" : L"0",
                    error);
}

}  // namespace kiki::native
