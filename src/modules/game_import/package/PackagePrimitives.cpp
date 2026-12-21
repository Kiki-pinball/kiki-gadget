#include "PackageDetail.h"

#include <algorithm>
#include <limits>

namespace kiki::native::package::detail {

void setError(std::wstring *out, const std::wstring &message) {
    if (out) *out = message;
}

std::uint16_t u16(const std::uint8_t *bytes) {
    return static_cast<std::uint16_t>(bytes[0] | bytes[1] << 8);
}

std::uint32_t u32(const std::uint8_t *bytes) {
    return static_cast<std::uint32_t>(bytes[0]) |
           static_cast<std::uint32_t>(bytes[1]) << 8 |
           static_cast<std::uint32_t>(bytes[2]) << 16 |
           static_cast<std::uint32_t>(bytes[3]) << 24;
}

std::uint64_t u64(const std::uint8_t *bytes) {
    return static_cast<std::uint64_t>(u32(bytes)) |
           static_cast<std::uint64_t>(u32(bytes + 4)) << 32;
}

std::string hex(const std::uint8_t *bytes, size_t count) {
    static constexpr char digits[] = "0123456789abcdef";
    std::string result(count * 2, '0');
    for (size_t index = 0; index < count; ++index) {
        result[index * 2] = digits[bytes[index] >> 4];
        result[index * 2 + 1] = digits[bytes[index] & 15];
    }
    return result;
}

bool validUtf8(std::string_view text) {
    if (text.empty()) return true;
#ifdef _WIN32
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                               static_cast<int>(text.size()), nullptr, 0) > 0;
#else
    return !wide(std::string(text)).empty();
#endif
}

#ifdef _WIN32
bool sameIdentity(const BY_HANDLE_FILE_INFORMATION &left,
                  const BY_HANDLE_FILE_INFORMATION &right) {
    return left.dwVolumeSerialNumber == right.dwVolumeSerialNumber &&
           left.nFileIndexHigh == right.nFileIndexHigh &&
           left.nFileIndexLow == right.nFileIndexLow &&
           left.nFileSizeHigh == right.nFileSizeHigh &&
           left.nFileSizeLow == right.nFileSizeLow &&
           left.ftLastWriteTime.dwHighDateTime ==
               right.ftLastWriteTime.dwHighDateTime &&
           left.ftLastWriteTime.dwLowDateTime ==
               right.ftLastWriteTime.dwLowDateTime;
}

bool readAt(HANDLE file, std::uint64_t offset, void *output, size_t bytes,
            std::wstring *error) {
    if (offset > static_cast<std::uint64_t>(
                     std::numeric_limits<LONGLONG>::max()) ||
        bytes > MAXDWORD) {
        setError(error, L"A file structure exceeds the native inspection limits.");
        return false;
    }
    LARGE_INTEGER position{};
    position.QuadPart = static_cast<LONGLONG>(offset);
    DWORD got = 0;
    if (SetFilePointerEx(file, position, nullptr, FILE_BEGIN) &&
        ReadFile(file, output, static_cast<DWORD>(bytes), &got, nullptr) &&
        got == bytes)
        return true;
    setError(error, L"A file is truncated or unreadable: " +
                        windowsError(GetLastError()));
    return false;
}
#endif

}  // namespace kiki::native::package::detail
