#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <winioctl.h>

#include "Relink.h"
#include "RelinkDetail.h"

#include "../../../platform/windows/PortableEnvironment.h"

#include <algorithm>
#include <array>
#include <cwctype>
#include <deque>

namespace fs = std::filesystem;

namespace kiki::native::relink {
namespace {

struct MountPointData {
    DWORD tag;
    USHORT dataLength;
    USHORT reserved;
    USHORT substituteOffset;
    USHORT substituteLength;
    USHORT printOffset;
    USHORT printLength;
    wchar_t pathBuffer[1];
};
static_assert(offsetof(MountPointData, pathBuffer) == 16);

}  // namespace

bool junctionTarget(const std::wstring &path, std::wstring *target,
                    std::wstring *error) {
    if (!target) return false;
    HANDLE handle = CreateFileW(extendedLengthPath(path).c_str(), 0,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS,
        nullptr);
    std::array<std::uint8_t, MAXIMUM_REPARSE_DATA_BUFFER_SIZE> storage{};
    DWORD returned = 0;
    if (handle == INVALID_HANDLE_VALUE ||
        !DeviceIoControl(handle, FSCTL_GET_REPARSE_POINT, nullptr, 0,
                         storage.data(), static_cast<DWORD>(storage.size()),
                         &returned, nullptr)) {
        if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
        detail::setError(error, L"Cannot read junction " + path + L": " +
                            windowsError(GetLastError()));
        return false;
    }
    CloseHandle(handle);
    const auto *data = reinterpret_cast<const MountPointData *>(storage.data());
    if (data->tag != IO_REPARSE_TAG_MOUNT_POINT) {
        detail::setError(error, L"The selected reparse point is not a junction.");
        return false;
    }
    const size_t characters = data->substituteLength / sizeof(wchar_t);
    const size_t start = data->substituteOffset / sizeof(wchar_t);
    const size_t available = data->dataLength >= 8
        ? (data->dataLength - 8) / sizeof(wchar_t) : 0;
    if (start > available || characters > available - start) {
        detail::setError(error, L"The junction reparse payload is malformed.");
        return false;
    }
    target->assign(data->pathBuffer + start,
                   data->pathBuffer + start + characters);
    *target = detail::stripPrefix(*target);
    return true;
}

bool createJunction(const std::wstring &target, const std::wstring &path,
                    std::wstring *error, bool *unsupported) {
    if (unsupported) *unsupported = false;
    if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES ||
        !CreateDirectoryW(path.c_str(), nullptr)) {
        detail::setError(error, L"Cannot create junction directory " + path + L".");
        return false;
    }
    std::wstring substitute = detail::absolute(target);
    if (substitute.rfind(L"\\\\", 0) == 0)
        substitute = L"\\??\\UNC\\" + substitute.substr(2);
    else substitute = L"\\??\\" + substitute;
    const std::wstring print = detail::absolute(target);
    const size_t pathBytes = (substitute.size() + 1 + print.size() + 1) *
                             sizeof(wchar_t);
    const size_t total = offsetof(MountPointData, pathBuffer) + pathBytes;
    if (total > MAXIMUM_REPARSE_DATA_BUFFER_SIZE) {
        RemoveDirectoryW(path.c_str());
        detail::setError(error, L"The junction target is too long.");
        return false;
    }
    std::array<std::uint8_t, MAXIMUM_REPARSE_DATA_BUFFER_SIZE> storage{};
    auto *data = reinterpret_cast<MountPointData *>(storage.data());
    data->tag = IO_REPARSE_TAG_MOUNT_POINT;
    data->substituteOffset = 0;
    data->substituteLength =
        static_cast<USHORT>(substitute.size() * sizeof(wchar_t));
    data->printOffset = static_cast<USHORT>(
        (substitute.size() + 1) * sizeof(wchar_t));
    data->printLength = static_cast<USHORT>(print.size() * sizeof(wchar_t));
    std::copy(substitute.begin(), substitute.end(), data->pathBuffer);
    std::copy(print.begin(), print.end(),
              data->pathBuffer + substitute.size() + 1);
    data->dataLength = static_cast<USHORT>(8 + pathBytes);
    HANDLE handle = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr,
        OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS,
        nullptr);
    DWORD returned = 0;
    const bool ok = handle != INVALID_HANDLE_VALUE &&
        DeviceIoControl(handle, FSCTL_SET_REPARSE_POINT, data,
                        data->dataLength + 8, nullptr, 0, &returned, nullptr);
    const DWORD failure = ok ? ERROR_SUCCESS : GetLastError();
    if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
    if (!ok) {
        RemoveDirectoryW(path.c_str());
        if (failure == ERROR_INVALID_FUNCTION || failure == ERROR_NOT_SUPPORTED) {
            if (unsupported) *unsupported = true;
            detail::setError(error, L"Windows cannot create folder junctions here:\r\n" +
                fs::path(path).parent_path().wstring() +
                L"\r\nKeep ROMs and saves beside the table or put the table on a local NTFS drive.");
            return false;
        }
        detail::setError(error, L"Cannot create junction " + path + L": " +
                            windowsError(failure));
        return false;
    }
    return true;
}

namespace detail {

bool scan(const fs::path &root, std::vector<Junction> *junctions,
          std::wstring *error) {
    junctions->clear();
    std::deque<fs::path> pending{root};
    while (!pending.empty()) {
        const fs::path parent = pending.front();
        pending.pop_front();
        WIN32_FIND_DATAW data{};
        HANDLE find = FindFirstFileW(
            extendedLengthPath((parent / L"*").wstring()).c_str(), &data);
        if (find == INVALID_HANDLE_VALUE) {
            setError(error, L"Cannot scan relink directory " + parent.wstring() +
                                L": " + windowsError(GetLastError()));
            return false;
        }
        do {
            if (wcscmp(data.cFileName, L".") == 0 ||
                wcscmp(data.cFileName, L"..") == 0 ||
                !(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
            const fs::path path = parent / data.cFileName;
            if (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
                if (data.dwReserved0 != IO_REPARSE_TAG_MOUNT_POINT) continue;
                std::wstring target;
                if (!junctionTarget(path.wstring(), &target, error)) {
                    FindClose(find);
                    return false;
                }
                junctions->push_back({path, std::move(target)});
            } else pending.push_back(path);
        } while (FindNextFileW(find, &data));
        const DWORD findError = GetLastError();
        FindClose(find);
        if (findError != ERROR_NO_MORE_FILES) {
            setError(error, L"Cannot complete the relink directory scan.");
            return false;
        }
    }
    return true;
}

}  // namespace detail
}  // namespace kiki::native::relink
