#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "FrontendMaintenance.h"
#include "modules/vpx/companion_files/CompanionFiles.h"
#include "modules/vpx/companion_files/StarterSettings.h"

#include "../../../platform/windows/PortableEnvironment.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <filesystem>

namespace fs = std::filesystem;

namespace kiki::native::maintenance {
namespace {

void setError(std::wstring *error, const std::wstring &message) {
    if (error) *error = message;
}

bool createSidecar(const std::wstring &tableFile, const std::string &bytes,
                   std::wstring *createdSidecar, std::wstring *error, bool folderNamed) {
    if (createdSidecar) createdSidecar->clear();
    const fs::path table(tableFile);
    if (!regularFile(tableFile) || _wcsicmp(table.extension().c_str(), L".vpx") != 0) {
        setError(error, L"Choose an existing .vpx table file first.");
        return false;
    }
    const auto sidecar = companion_files::namedPath(table, companion_files::Kind::Ini,
        folderNamed ? companion_files::Mode::Shared : companion_files::Mode::PerTable);
    if (GetFileAttributesW(sidecar.c_str()) != INVALID_FILE_ATTRIBUTES) {
        setError(error, L"Kiki will not overwrite the existing table INI: " + sidecar.wstring());
        return false;
    }
    HANDLE file = CreateFileW(sidecar.c_str(), GENERIC_WRITE, 0, nullptr,
                              CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        setError(error, L"Cannot create the table sidecar: " +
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
    if (!ok) {
        DeleteFileW(sidecar.c_str());
        setError(error, L"Cannot write the table sidecar: " +
                            windowsError(failure));
        return false;
    }
    if (createdSidecar) *createdSidecar = sidecar.wstring();
    if (error) error->clear();
    return true;
}

}  // namespace

bool createProfileSidecar(const std::wstring &tableFile,
                          const std::string &gameIdentity,
                          const std::string &version,
                          std::wstring *createdSidecar,
                          std::wstring *error, bool folderNamed, const std::string &initialSettings) {
    if (gameIdentity.empty() || version.empty()) {
        setError(error, L"The extracted game identity is incomplete.");
        return false;
    }
    return createSidecar(tableFile, initialSettings.empty() ? std::string(companion_files::starterIni) : initialSettings, createdSidecar, error, folderNamed);
}

}  // namespace kiki::native::maintenance
