#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "FrontendMaintenance.h"

#include "../../../platform/windows/PortableEnvironment.h"

#include <windows.h>

#include <filesystem>

namespace fs = std::filesystem;

namespace kiki::native::maintenance {
namespace {

void setError(std::wstring *error, const std::wstring &message) {
    if (error) *error = message;
}

}  // namespace

bool replaceFileTransactionally(const std::wstring &source,
                                const std::wstring &destination,
                                const std::wstring &transactionId,
                                std::wstring *error) {
    if (!regularFile(source) || !regularFile(destination) ||
        _wcsicmp(source.c_str(), destination.c_str()) == 0) {
        setError(error, L"The replacement file paths are invalid.");
        return false;
    }
    const fs::path target(destination);
    const fs::path rollback = target.parent_path() /
        (target.filename().wstring() + L"." + transactionId + L".kiki-old");
    const fs::path staged = target.parent_path() /
        (target.filename().wstring() + L"." + transactionId + L".kiki-new");
    std::error_code failure;
    if (fs::exists(rollback, failure) || fs::exists(staged, failure)) {
        setError(error, L"A replacement transaction file already exists.");
        return false;
    }
    fs::copy_file(source, staged, fs::copy_options::none, failure);
    if (failure) {
        const std::string detail = failure.message();
        setError(error, L"Cannot stage the selected update: " +
                            std::wstring(detail.begin(), detail.end()));
        return false;
    }
    if (!MoveFileExW(target.c_str(), rollback.c_str(), MOVEFILE_WRITE_THROUGH)) {
        const DWORD code = GetLastError();
        fs::remove(staged, failure);
        setError(error, L"Cannot prepare the existing file for replacement: " +
                            windowsError(code));
        return false;
    }
    if (!MoveFileExW(staged.c_str(), target.c_str(), MOVEFILE_WRITE_THROUGH)) {
        const DWORD code = GetLastError();
        MoveFileExW(rollback.c_str(), target.c_str(), MOVEFILE_WRITE_THROUGH);
        fs::remove(staged, failure);
        setError(error, L"Cannot install the selected update: " +
                            windowsError(code));
        return false;
    }
    fs::remove(rollback, failure);
    if (failure) {
        setError(error, L"The file was replaced, but its temporary rollback file could not be removed.");
        return false;
    }
    if (error) error->clear();
    return true;
}

}  // namespace kiki::native::maintenance
