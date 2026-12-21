#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "SignedUpdateDetail.h"

#include <windows.h>
#include <bcrypt.h>

#include <array>
#include <limits>

namespace kiki::native::update {
namespace {

std::wstring winError(const wchar_t *operation, DWORD code) {
    wchar_t *buffer = nullptr;
    const DWORD length = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
            FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, code, 0, reinterpret_cast<wchar_t *>(&buffer), 0, nullptr);
    std::wstring message = length && buffer ? std::wstring(buffer, length)
                                             : std::to_wstring(code);
    if (buffer) LocalFree(buffer);
    while (!message.empty() &&
           (message.back() == L'\r' || message.back() == L'\n' ||
            message.back() == L' '))
        message.pop_back();
    return std::wstring(operation) + L": " + message;
}

std::string hex(const std::uint8_t *bytes, size_t size) {
    static constexpr char digits[] = "0123456789abcdef";
    std::string output(size * 2, '0');
    for (size_t index = 0; index < size; ++index) {
        output[index * 2] = digits[bytes[index] >> 4];
        output[index * 2 + 1] = digits[bytes[index] & 15];
    }
    return output;
}

}  // namespace

namespace detail {

bool sha256(const std::uint8_t *bytes, size_t size,
            std::array<std::uint8_t, 32> *digest, std::wstring *error) {
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    NTSTATUS status = BCryptOpenAlgorithmProvider(
        &algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0);
    if (status >= 0)
        status = BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0);
    if (status >= 0 && size)
        status = BCryptHashData(hash, const_cast<PUCHAR>(bytes),
                                static_cast<ULONG>(size), 0);
    if (status >= 0)
        status = BCryptFinishHash(hash, digest->data(),
                                  static_cast<ULONG>(digest->size()), 0);
    if (hash) BCryptDestroyHash(hash);
    if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
    if (status < 0) {
        setError(error, L"Windows CNG could not calculate SHA-256 (NTSTATUS " +
                            std::to_wstring(static_cast<long>(status)) + L").");
        return false;
    }
    return true;
}

}  // namespace detail

bool sha256Bytes(std::string_view bytes, std::string *output,
                 std::wstring *error) {
    if (!output || bytes.size() > std::numeric_limits<ULONG>::max()) {
        detail::setError(error, L"Cannot hash these bytes.");
        return false;
    }
    std::array<std::uint8_t, 32> digest{};
    if (!detail::sha256(reinterpret_cast<const std::uint8_t *>(bytes.data()),
                        bytes.size(), &digest, error))
        return false;
    *output = hex(digest.data(), digest.size());
    if (error) error->clear();
    return true;
}

bool sha256File(const std::wstring &path, std::string *output,
                std::wstring *error, FileHashSharing sharing) {
    if (!output) return false;
    const DWORD shareMode = FILE_SHARE_READ |
        (sharing == FileHashSharing::ReadWrite ? FILE_SHARE_WRITE : 0);
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, shareMode,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                              nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        detail::setError(error, winError(L"Cannot open update file", GetLastError()));
        return false;
    }
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    NTSTATUS status = BCryptOpenAlgorithmProvider(
        &algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0);
    if (status >= 0)
        status = BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0);
    std::array<std::uint8_t, 64 * 1024> buffer{};
    while (status >= 0) {
        DWORD read = 0;
        if (!ReadFile(file, buffer.data(), static_cast<DWORD>(buffer.size()),
                      &read, nullptr)) {
            status = static_cast<NTSTATUS>(0xC0000001L);
            break;
        }
        if (!read) break;
        status = BCryptHashData(hash, buffer.data(), read, 0);
    }
    std::array<std::uint8_t, 32> digest{};
    if (status >= 0)
        status = BCryptFinishHash(hash, digest.data(), digest.size(), 0);
    if (hash) BCryptDestroyHash(hash);
    if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
    CloseHandle(file);
    if (status < 0) {
        detail::setError(error, L"Could not calculate the update file SHA-256.");
        return false;
    }
    *output = hex(digest.data(), digest.size());
    if (error) error->clear();
    return true;
}

}  // namespace kiki::native::update
