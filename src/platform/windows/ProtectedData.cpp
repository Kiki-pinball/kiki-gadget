#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "ProtectedData.h"
#include "PortableEnvironment.h"
#include <wincrypt.h>
#include <vector>

namespace kiki::native::protected_data {
namespace {
bool failure(std::wstring *error) {
    if (error) *error = L"Windows could not protect or unlock the saved account: " + windowsError(GetLastError());
    return false;
}
}
bool protect(const std::string &plain, std::string *encoded, std::wstring *error) {
    if (!encoded || plain.size() > 1024 * 1024) return false;
    DATA_BLOB input{static_cast<DWORD>(plain.size()), reinterpret_cast<BYTE *>(const_cast<char *>(plain.data()))}, output{};
    if (!CryptProtectData(&input, L"Kiki Gadget account", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output)) return failure(error);
    DWORD size = 0;
    bool ok = CryptBinaryToStringA(output.pbData, output.cbData, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, nullptr, &size) != FALSE;
    std::string text(size, '\0');
    if (ok) ok = CryptBinaryToStringA(output.pbData, output.cbData, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, text.data(), &size) != FALSE;
    LocalFree(output.pbData);
    if (!ok) return failure(error);
    while (!text.empty() && text.back() == '\0') text.pop_back();
    *encoded = std::move(text);
    return true;
}
bool unprotect(const std::string &encoded, std::string *plain, std::wstring *error) {
    if (!plain || encoded.size() > 2 * 1024 * 1024) return false;
    DWORD size = 0;
    if (!CryptStringToBinaryA(encoded.data(), static_cast<DWORD>(encoded.size()), CRYPT_STRING_BASE64, nullptr, &size, nullptr, nullptr)) return failure(error);
    std::vector<BYTE> bytes(size);
    if (!CryptStringToBinaryA(encoded.data(), static_cast<DWORD>(encoded.size()), CRYPT_STRING_BASE64, bytes.data(), &size, nullptr, nullptr)) return failure(error);
    DATA_BLOB input{size, bytes.data()}, output{};
    if (!CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output)) return failure(error);
    plain->assign(reinterpret_cast<char *>(output.pbData), output.cbData);
    SecureZeroMemory(output.pbData, output.cbData);
    LocalFree(output.pbData);
    return true;
}
}
