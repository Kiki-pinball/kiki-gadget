#define WIN32_LEAN_AND_MEAN
#include "FileTail.h"

#include "../../../platform/windows/PortableEnvironment.h"

#include <windows.h>

#include <algorithm>
#include <vector>

namespace kiki::native::file_tail {

void Reader::reset() {
    offset_ = 0;
    volumeSerial_ = 0;
    fileIndex_ = 0;
    identityKnown_ = false;
}

Update Reader::poll(const std::wstring &path, std::wstring *error) {
    Update update;
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ,
                              FILE_SHARE_READ | FILE_SHARE_WRITE |
                                  FILE_SHARE_DELETE,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                              nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        const DWORD code = GetLastError();
        if (code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND) {
            update.missing = true;
            if (identityKnown_ || offset_) {
                reset();
                update.changed = true;
                update.reset = true;
            }
            if (error) error->clear();
            return update;
        }
        if (error) *error = L"Could not read the trace: " + windowsError(code);
        return update;
    }
    BY_HANDLE_FILE_INFORMATION information{};
    LARGE_INTEGER size{};
    if (!GetFileInformationByHandle(file, &information) ||
        !GetFileSizeEx(file, &size)) {
        const DWORD code = GetLastError();
        CloseHandle(file);
        if (error) *error = L"Could not inspect the trace: " + windowsError(code);
        return update;
    }
    const std::uint64_t index =
        (static_cast<std::uint64_t>(information.nFileIndexHigh) << 32u) |
        information.nFileIndexLow;
    const std::uint64_t fileSize = static_cast<std::uint64_t>(size.QuadPart);
    const bool replaced = identityKnown_ &&
        (volumeSerial_ != information.dwVolumeSerialNumber ||
         fileIndex_ != index);
    const bool truncated = fileSize < offset_;
    if (!identityKnown_ || replaced || truncated) {
        update.reset = identityKnown_;
        offset_ = fileSize > retainedBytes_ ? fileSize - retainedBytes_ : 0;
    }
    identityKnown_ = true;
    volumeSerial_ = information.dwVolumeSerialNumber;
    fileIndex_ = index;
    update.fileSize = fileSize;
    if (fileSize > offset_) {
        const std::uint64_t available = fileSize - offset_;
        const DWORD length = static_cast<DWORD>(std::min<std::uint64_t>(
            available, static_cast<std::uint64_t>(retainedBytes_)));
        LARGE_INTEGER position{};
        position.QuadPart = static_cast<LONGLONG>(
            available > retainedBytes_ ? fileSize - retainedBytes_ : offset_);
        if (SetFilePointerEx(file, position, nullptr, FILE_BEGIN)) {
            std::vector<char> bytes(length);
            DWORD read = 0;
            if (ReadFile(file, bytes.data(), length, &read, nullptr)) {
                update.appended.assign(bytes.data(), read);
                update.changed = read != 0 || update.reset;
            }
        }
        offset_ = fileSize;
    } else {
        update.changed = update.reset;
    }
    CloseHandle(file);
    if (error) error->clear();
    return update;
}

}  // namespace kiki::native::file_tail
