#pragma once
#include <algorithm>
#include <cwctype>
#include <cstdint>
#include <string>
#include <string_view>

namespace kiki::native::download_detail {
// Download endpoints sometimes return a successful sign-in/confirmation page.
// Classify that response before applying binary file-size or checksum checks.
inline std::wstring downloadResponseError(unsigned status, std::wstring_view contentType,
                                          std::string_view prefix = {}) {
    const auto http = L" (HTTP " + std::to_wstring(status) + L").";
    if (status != 200) {
        const wchar_t *reason = L"The download request failed";
        if (status == 401) reason = L"The download requires sign-in, or the saved sign-in has expired";
        else if (status == 403) reason = L"The download service denied access to this file";
        else if (status == 404) reason = L"The download service could not find this file";
        else if (status == 429) reason = L"The download service is limiting requests; try again later";
        else if (status >= 500) reason = L"The download service encountered a server error";
        else if (status >= 300 && status < 400) reason = L"The download service returned a redirect instead of the file";
        return std::wstring(reason) + http;
    }
    std::wstring type(contentType);
    std::transform(type.begin(), type.end(), type.begin(), [](wchar_t c) { return std::towlower(c); });
    std::string start(prefix.substr(0, 256));
    std::transform(start.begin(), start.end(), start.begin(), [](unsigned char c) { return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c; });
    const auto first = start.find_first_not_of(" \t\r\n");
    if (first != std::string::npos) start.erase(0, first);
    if (type.find(L"text/html") != std::wstring::npos || type.find(L"application/xhtml+xml") != std::wstring::npos ||
        start.rfind("<!doctype html", 0) == 0 || start.rfind("<html", 0) == 0)
        return L"The download service returned an HTML page instead of the file" + http +
               L" It may be a sign-in, access, or download-confirmation page; no file was saved.";
    if (type.find(L"application/json") != std::wstring::npos || type.find(L"+json") != std::wstring::npos)
        return L"The download service returned a JSON response instead of the file" + http;
    return {};
}
inline std::wstring downloadSizeError(std::uint64_t expected, std::uint64_t received, bool complete) {
    return std::wstring(complete ? L"The downloaded file has " : L"The download exceeded the expected size after receiving ") +
           std::to_wstring(received) + L" bytes; expected " + std::to_wstring(expected) +
           L" bytes. The file was not saved.";
}
}  // namespace kiki::native::download_detail
