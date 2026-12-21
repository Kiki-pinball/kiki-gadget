#include "PackageDetail.h"

namespace kiki::native::package {

bool readBoundedFile(const std::wstring &path, std::uint64_t maximum,
                     std::vector<std::uint8_t> *bytes, std::wstring *error) {
    if (!bytes) return false;
    bytes->clear();
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                              nullptr);
    LARGE_INTEGER size{};
    BY_HANDLE_FILE_INFORMATION before{}, after{};
    if (file == INVALID_HANDLE_VALUE || !GetFileSizeEx(file, &size) ||
        size.QuadPart < 0 ||
        static_cast<std::uint64_t>(size.QuadPart) > maximum ||
        !GetFileInformationByHandle(file, &before)) {
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
        detail::setError(
            error, L"The inspected file is unavailable or exceeds its size limit.");
        return false;
    }
    bytes->resize(static_cast<size_t>(size.QuadPart));
    DWORD got = 0;
    const bool read = bytes->empty() ||
        (bytes->size() <= MAXDWORD &&
         ReadFile(file, bytes->data(), static_cast<DWORD>(bytes->size()), &got,
                  nullptr) && got == bytes->size());
    const bool stable = GetFileInformationByHandle(file, &after) &&
                        detail::sameIdentity(before, after);
    CloseHandle(file);
    if (!read || !stable) {
        bytes->clear();
        detail::setError(error,
                         L"The inspected file changed or became unreadable.");
        return false;
    }
    return true;
}

bool hashFile(const std::wstring &path, FileDigests *digests,
              std::wstring *error) {
    if (!digests) return false;
    *digests = {};
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                              nullptr);
    BY_HANDLE_FILE_INFORMATION before{}, after{};
    if (file == INVALID_HANDLE_VALUE ||
        !GetFileInformationByHandle(file, &before)) {
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
        detail::setError(error, L"The inspected file is unavailable.");
        return false;
    }
    const bool hashed = detail::hashOpenFile(file, digests, error);
    const bool stable = GetFileInformationByHandle(file, &after) &&
                        detail::sameIdentity(before, after);
    CloseHandle(file);
    if (!hashed || !stable) {
        if (hashed)
            detail::setError(error, L"The inspected file changed while hashed.");
        return false;
    }
    return true;
}

bool hashFileRange(const std::wstring &path, std::uint64_t offset,
                   std::uint64_t size, FileDigests *digests,
                   std::wstring *error) {
    if (!digests || offset > static_cast<std::uint64_t>(MAXLONGLONG))
        return false;
    *digests = {};
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ,
                              nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN,
                              nullptr);
    LARGE_INTEGER fileSize{};
    BY_HANDLE_FILE_INFORMATION before{}, after{};
    if (file == INVALID_HANDLE_VALUE || !GetFileSizeEx(file, &fileSize) ||
        !GetFileInformationByHandle(file, &before) ||
        offset > static_cast<std::uint64_t>(fileSize.QuadPart) ||
        size > static_cast<std::uint64_t>(fileSize.QuadPart) - offset) {
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
        detail::setError(error, L"The package payload range is outside the file.");
        return false;
    }
    const bool hashed =
        detail::hashFileRangeOnHandle(file, offset, size, digests, error);
    const bool stable = GetFileInformationByHandle(file, &after) &&
                        detail::sameIdentity(before, after);
    CloseHandle(file);
    if (!hashed || !stable) {
        detail::setError(error,
                         L"The package payload changed or could not be hashed.");
        return false;
    }
    if (error) error->clear();
    return true;
}

}  // namespace kiki::native::package
