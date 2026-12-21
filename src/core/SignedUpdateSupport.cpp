#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "SignedUpdateDetail.h"

#include "../modules/updates/download/DriveUrls.h"

#include <windows.h>
#include <winhttp.h>

#include <algorithm>
#include <cctype>

namespace kiki::native::update::detail {

void setError(std::wstring *out, const std::wstring &message) {
    if (out) *out = message;
}

bool isHex(std::string_view value, size_t length) {
    return value.size() == length &&
        std::all_of(value.begin(), value.end(), [](unsigned char character) {
            return std::isxdigit(character) != 0;
        });
}

std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char character) {
                       return static_cast<char>(std::tolower(character));
                   });
    return value;
}

std::wstring wide(std::string_view text) {
    if (text.empty()) return {};
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                            text.data(),
                                            static_cast<int>(text.size()),
                                            nullptr, 0);
    if (length <= 0) return {};
    std::wstring output(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                        static_cast<int>(text.size()), output.data(), length);
    return output;
}

bool validHttpsUrl(const std::wstring &url) {
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof(parts);
    parts.dwSchemeLength = static_cast<DWORD>(-1);
    parts.dwHostNameLength = static_cast<DWORD>(-1);
    parts.dwUserNameLength = static_cast<DWORD>(-1);
    parts.dwPasswordLength = static_cast<DWORD>(-1);
    return WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0,
                           &parts) &&
        parts.nScheme == INTERNET_SCHEME_HTTPS && parts.dwHostNameLength > 0 &&
        parts.dwUserNameLength == 0 && parts.dwPasswordLength == 0;
}

namespace {

bool validDriveId(std::wstring_view id) {
    return id.size() >= 10 &&
        std::all_of(id.begin(), id.end(), [](wchar_t character) {
            return (character >= L'a' && character <= L'z') ||
                   (character >= L'A' && character <= L'Z') ||
                   (character >= L'0' && character <= L'9') ||
                   character == L'_' || character == L'-';
        });
}

}  // namespace

std::wstring normalizedDownloadUrl(const std::wstring &url) {
    constexpr std::wstring_view filePrefix =
        L"https://drive.google.com/file/d/";
    constexpr std::wstring_view openPrefix =
        L"https://drive.google.com/open?id=";
    constexpr std::wstring_view ucPrefix = L"https://drive.google.com/uc?id=";
    std::wstring id;
    if (url.rfind(filePrefix, 0) == 0) {
        const size_t start = filePrefix.size();
        const size_t end = url.find(L'/', start);
        id = url.substr(start, end == std::wstring::npos
                                   ? std::wstring::npos : end - start);
    } else if (url.rfind(openPrefix, 0) == 0) {
        const size_t start = openPrefix.size();
        const size_t end = url.find(L'&', start);
        id = url.substr(start, end == std::wstring::npos
                                   ? std::wstring::npos : end - start);
    } else if (url.rfind(ucPrefix, 0) == 0) {
        const size_t start = ucPrefix.size();
        const size_t end = url.find(L'&', start);
        id = url.substr(start, end == std::wstring::npos
                                   ? std::wstring::npos : end - start);
    }
    if (!validDriveId(id)) return url;
    return drive::downloadUrl(id);
}

bool decodeBase64(std::string_view text, std::vector<std::uint8_t> *output) {
    output->clear();
    if (text.empty() || text.size() % 4 != 0) return false;
    auto digit = [](unsigned char character) -> int {
        if (character >= 'A' && character <= 'Z') return character - 'A';
        if (character >= 'a' && character <= 'z') return character - 'a' + 26;
        if (character >= '0' && character <= '9') return character - '0' + 52;
        if (character == '+') return 62;
        if (character == '/') return 63;
        return -1;
    };
    output->reserve(text.size() / 4 * 3);
    for (size_t offset = 0; offset < text.size(); offset += 4) {
        const bool last = offset + 4 == text.size();
        const int a = digit(static_cast<unsigned char>(text[offset]));
        const int b = digit(static_cast<unsigned char>(text[offset + 1]));
        const int c = text[offset + 2] == '=' ? -2
            : digit(static_cast<unsigned char>(text[offset + 2]));
        const int d = text[offset + 3] == '=' ? -2
            : digit(static_cast<unsigned char>(text[offset + 3]));
        if (a < 0 || b < 0 || c == -1 || d == -1 ||
            (c == -2 && d != -2) || (!last && (c == -2 || d == -2)))
            return false;
        output->push_back(static_cast<std::uint8_t>((a << 2) | (b >> 4)));
        if (c >= 0) {
            output->push_back(static_cast<std::uint8_t>((b << 4) | (c >> 2)));
            if (d >= 0)
                output->push_back(static_cast<std::uint8_t>((c << 6) | d));
            else if ((c & 3) != 0)
                return false;
        } else if ((b & 15) != 0) {
            return false;
        }
    }
    return true;
}

}  // namespace kiki::native::update::detail
