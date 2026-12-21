#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "WorkbenchDetail.h"

#include "modules/game_import/relink/Relink.h"
#include "modules/game_library/stern/SternReleaseCatalog.h"
#include "../../../core/SignedUpdateContract.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <tuple>

namespace fs = std::filesystem;

namespace kiki::native::workbench {

using namespace detail;

bool validateVpxPackage(const std::wstring &package,
                        std::uint64_t expectedBytes,
                        std::wstring *error) {
    if (!expectedBytes || !regularFile(package)) {
        setError(error, L"The VPX package is missing.");
        return false;
    }
    std::error_code failure;
    const auto bytes = fs::file_size(fs::path(package), failure);
    if (failure || bytes != expectedBytes) {
        setError(error,
                 L"The VPX package size does not match Kiki's embedded contract.");
        return false;
    }
    constexpr std::array<unsigned char, 8> compoundSignature{
        0xD0, 0xCF, 0x11, 0xE0, 0xA1, 0xB1, 0x1A, 0xE1};
    std::array<unsigned char, compoundSignature.size()> signature{};
    std::ifstream input(fs::path(package), std::ios::binary);
    input.read(reinterpret_cast<char *>(signature.data()),
               static_cast<std::streamsize>(signature.size()));
    if (!input || signature != compoundSignature) {
        setError(error,
                 L"The downloaded file is not a Visual Pinball table package.");
        return false;
    }
    if (error) error->clear();
    return true;
}

bool publishVpxPackage(const std::wstring &package,
                       std::uint64_t expectedBytes,
                       const std::wstring &tablesRoot,
                       const std::wstring &tableFolder,
                       const std::wstring &fileName,
                       std::wstring *installedFile,
                       std::wstring *error) {
    if (installedFile) installedFile->clear();
    const fs::path folderSegment(tableFolder);
    const fs::path fileSegment(fileName);
    if (!directoryExists(tablesRoot) || tableFolder.empty() || fileName.empty() ||
        folderSegment != folderSegment.filename() ||
        fileSegment != fileSegment.filename() ||
        _wcsicmp(fileSegment.extension().c_str(), L".vpx") != 0) {
        setError(error, L"The VPX publication target is unsafe or incomplete.");
        return false;
    }
    if (!validateVpxPackage(package, expectedBytes, error)) return false;

    const fs::path targetDirectory = fs::path(tablesRoot) / folderSegment;
    const fs::path target = targetDirectory / fileSegment;
    std::error_code failure;
    const bool directoryWasPresent = fs::is_directory(targetDirectory, failure);
    failure.clear();
    fs::create_directories(targetDirectory, failure);
    if (failure || !fs::is_directory(targetDirectory)) {
        setError(error, L"Cannot create the table package directory: " +
                            wide(failure.message()));
        return false;
    }
    if (fs::exists(target, failure)) {
        std::wstring validationError;
        if (!failure && validateVpxPackage(target.wstring(), expectedBytes,
                                           &validationError)) {
            if (installedFile) *installedFile = target.wstring();
            if (error) error->clear();
            return true;
        }
        setError(error,
                 L"Kiki will not overwrite the existing table file:\r\n" +
                     target.wstring());
        return false;
    }

    const fs::path staged = targetDirectory /
        (fileSegment.wstring() + L".kiki-stage-" +
         std::to_wstring(GetCurrentProcessId()) + L"-" +
         std::to_wstring(GetTickCount64()));
    const auto cleanup = [&]() {
        DeleteFileW(staged.c_str());
        if (!directoryWasPresent) {
            std::error_code ignored;
            fs::remove(targetDirectory, ignored);
        }
    };
    if (!CopyFileW(package.c_str(), staged.c_str(), TRUE)) {
        setError(error, L"Cannot stage the VPX package: " +
                            windowsError(GetLastError()));
        cleanup();
        return false;
    }
    if (!validateVpxPackage(staged.wstring(), expectedBytes, error)) {
        cleanup();
        return false;
    }
    if (!MoveFileExW(staged.c_str(), target.c_str(), MOVEFILE_WRITE_THROUGH)) {
        setError(error, L"Cannot publish the VPX package: " +
                            windowsError(GetLastError()));
        cleanup();
        return false;
    }
    if (installedFile) *installedFile = target.wstring();
    if (error) error->clear();
    return true;
}


}  // namespace kiki::native::workbench
