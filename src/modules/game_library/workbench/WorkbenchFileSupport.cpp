#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "WorkbenchDetail.h"

#include "../../../core/SignedUpdateContract.h"

#include <windows.h>

#include <array>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace kiki::native::workbench::detail {

bool ensureDirectory(const std::wstring &path, std::wstring *error) {
    std::error_code failure;
    fs::create_directories(fs::path(path), failure);
    if (!failure && directoryExists(path)) return true;
    setError(error, L"Cannot create " + path + L": " + wide(failure.message()));
    return false;
}

bool writeNewFile(const std::wstring &path, const std::string &bytes,
                  std::wstring *error) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr,
                              CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        setError(error, L"Cannot create " + path + L": " +
                            windowsError(GetLastError()));
        return false;
    }
    DWORD written = 0;
    const bool ok = bytes.size() <= MAXDWORD &&
                    WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()),
                              &written, nullptr) && written == bytes.size() &&
                    FlushFileBuffers(file);
    const DWORD failure = ok ? ERROR_SUCCESS : GetLastError();
    CloseHandle(file);
    if (ok) return true;
    DeleteFileW(path.c_str());
    setError(error, L"Cannot write " + path + L": " + windowsError(failure));
    return false;
}

bool isVpxCompoundFile(const std::wstring &path) {
    static constexpr std::array<unsigned char, 8> signature{
        0xd0, 0xcf, 0x11, 0xe0, 0xa1, 0xb1, 0x1a, 0xe1};
    std::ifstream input(fs::path(path), std::ios::binary);
    std::array<unsigned char, signature.size()> actual{};
    input.read(reinterpret_cast<char *>(actual.data()), actual.size());
    return input.gcount() == static_cast<std::streamsize>(actual.size()) &&
           actual == signature;
}

std::wstring uniqueBackupDirectory(const PortablePaths &paths,
                                   const std::wstring &operation) {
    SYSTEMTIME time{};
    GetLocalTime(&time);
    wchar_t stamp[64]{};
    swprintf_s(stamp, L"%04u%02u%02u-%02u%02u%02u-%03u-%lu", time.wYear,
               time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond,
               time.wMilliseconds, static_cast<unsigned long>(GetCurrentProcessId()));
    return joinPath(joinPath(paths.backupDirectory, L"workspaces"),
                    safeSegment(operation) + L"-" + stamp);
}

std::wstring baseName(const std::wstring &path) {
    return fs::path(path).filename().wstring();
}

std::string quoted(const std::wstring &value) {
    std::string output = utf8(value);
    std::string escaped;
    for (char c : output) {
        if (c == '\\' || c == '"') escaped.push_back('\\');
        escaped.push_back(c);
    }
    return "\"" + escaped + "\"";
}

bool writeSnapshotManifest(const Snapshot &snapshot,
                           std::wstring *error) {
    std::ostringstream manifest;
    manifest << "{\n  \"schema\": \"kiki-workspace-snapshot/v1\",\n"
             << "  \"operation\": " << quoted(snapshot.operation) << ",\n"
             << "  \"source\": " << quoted(snapshot.source) << ",\n"
             << "  \"before_sha256\": \"" << snapshot.originalSha256 << "\",\n"
             << "  \"after_sha256\": null\n}\n";
    const std::wstring temporary = snapshot.manifest + L".tmp-" +
                                   std::to_wstring(GetCurrentProcessId());
    DeleteFileW(temporary.c_str());
    if (!writeNewFile(temporary, manifest.str(), error)) return false;
    if (MoveFileExW(temporary.c_str(), snapshot.manifest.c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return true;
    const DWORD failure = GetLastError();
    DeleteFileW(temporary.c_str());
    setError(error, L"Cannot publish the workspace snapshot manifest: " +
                        windowsError(failure));
    return false;
}

}  // namespace kiki::native::workbench::detail
