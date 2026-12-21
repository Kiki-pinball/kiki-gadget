#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "WindowsHttpRequest.h"

#include "DownloadResume.h"
#include "SternHostPolicy.h"

#include "../../../platform/windows/PortableEnvironment.h"

#include <cwctype>
#include <string_view>
#include <utility>

namespace kiki::native::download_detail {

namespace {

constexpr unsigned kMaximumRedirects = 8;

bool startsWith(std::wstring_view text, std::wstring_view prefix) {
    return text.size() >= prefix.size() &&
           text.substr(0, prefix.size()) == prefix;
}

bool startsWithIgnoringCase(std::wstring_view text, std::wstring_view prefix) {
    if (text.size() < prefix.size()) return false;
    for (std::size_t index = 0; index < prefix.size(); ++index)
        if (std::towlower(text[index]) != std::towlower(prefix[index]))
            return false;
    return true;
}

bool containsRangeHeader(const std::vector<std::wstring> &headers) {
    for (const std::wstring &header : headers)
        if (startsWithIgnoringCase(header, L"Range:")) return true;
    return false;
}

/* WinHttpSendRequest takes every additional header in one CRLF-separated
 * block; a trailing CRLF is tolerated but not required. */
std::wstring joinHeaders(const std::vector<std::wstring> &headers) {
    std::wstring joined;
    for (const std::wstring &header : headers) {
        if (header.empty()) continue;
        if (!joined.empty()) joined += L"\r\n";
        joined += header;
    }
    return joined;
}

/* Header values that carry hex digests are plain ASCII; anything wider is
 * not a digest and is dropped rather than mangled. */
std::string narrowAscii(std::wstring_view text) {
    std::string narrow;
    narrow.reserve(text.size());
    for (wchar_t character : text) {
        if (character > 0x7f) return {};
        narrow.push_back(static_cast<char>(character));
    }
    return narrow;
}

bool readHeader(HINTERNET request, DWORD level, const wchar_t *name,
                std::wstring *value) {
    if (!value) return false;
    value->clear();
    DWORD bytes = 0;
    if (WinHttpQueryHeaders(request, level, name, WINHTTP_NO_OUTPUT_BUFFER,
                            &bytes, WINHTTP_NO_HEADER_INDEX) ||
        GetLastError() != ERROR_INSUFFICIENT_BUFFER ||
        bytes < sizeof(wchar_t))
        return false;
    std::wstring text(bytes / sizeof(wchar_t), L'\0');
    if (!WinHttpQueryHeaders(request, level, name, text.data(), &bytes,
                             WINHTTP_NO_HEADER_INDEX))
        return false;
    while (!text.empty() && text.back() == L'\0') text.pop_back();
    *value = std::wstring(resume_detail::trimSpaces(text));
    return !value->empty();
}

void fillResponse(HINTERNET request, DWORD status, HttpResponse *response) {
    if (!response) return;
    *response = {};
    response->status = status;
    std::wstring value;
    /* Content-Length is read as text: the numeric query form is a DWORD and
     * would truncate anything past 4 GiB. */
    if ((queryHeader(request, L"Content-Length", &value) ||
         readHeader(request, WINHTTP_QUERY_CONTENT_LENGTH,
                    WINHTTP_HEADER_NAME_BY_INDEX, &value)) &&
        resume_detail::parseUnsigned(value, &response->contentLength))
        response->hasContentLength = true;
    queryHeader(request, L"Content-Range", &response->contentRange);
    if (queryHeader(request, L"Accept-Ranges", &value))
        response->acceptsRanges = startsWithIgnoringCase(value, L"bytes");
    if (queryHeader(request, L"x-bz-info-large_file_sha1", &value))
        response->sha1Hex = narrowAscii(value);
    queryHeader(request, L"Content-Type", &response->contentType);
    queryHeader(request, L"Content-Disposition",
                &response->contentDisposition);
}

/* Set-Cookie repeats once per cookie, so the query walks the header index
 * until WinHTTP reports no further instance. */
void appendSetCookies(HINTERNET request, std::vector<std::wstring> *cookies) {
    DWORD index = 0;
    while (true) {
        DWORD bytes = 0;
        DWORD probeIndex = index;
        if (WinHttpQueryHeaders(request, WINHTTP_QUERY_SET_COOKIE,
                                WINHTTP_HEADER_NAME_BY_INDEX,
                                WINHTTP_NO_OUTPUT_BUFFER, &bytes,
                                &probeIndex) ||
            GetLastError() != ERROR_INSUFFICIENT_BUFFER ||
            bytes < sizeof(wchar_t))
            return;
        std::wstring text(bytes / sizeof(wchar_t), L'\0');
        DWORD readIndex = index;
        if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_SET_COOKIE,
                                 WINHTTP_HEADER_NAME_BY_INDEX, text.data(),
                                 &bytes, &readIndex))
            return;
        while (!text.empty() && text.back() == L'\0') text.pop_back();
        const std::wstring_view trimmed = resume_detail::trimSpaces(text);
        if (!trimmed.empty()) cookies->emplace_back(trimmed);
        /* WinHTTP advances the index past the header it returned; a stuck
         * index would loop forever on a malformed reply. */
        if (readIndex <= index) return;
        index = readIndex;
    }
}

bool sameHostIgnoringCase(std::wstring_view left, std::wstring_view right) {
    if (left.size() != right.size()) return false;
    for (std::size_t index = 0; index < left.size(); ++index)
        if (std::towlower(left[index]) != std::towlower(right[index]))
            return false;
    return true;
}

bool isRedirectStatus(DWORD status) {
    return status == 301 || status == 302 || status == 303 ||
           status == 307 || status == 308;
}

bool redirectLocation(HINTERNET request, std::wstring *location,
                      std::wstring *error) {
    DWORD bytes = 0;
    if (WinHttpQueryHeaders(
            request, WINHTTP_QUERY_LOCATION,
            WINHTTP_HEADER_NAME_BY_INDEX, WINHTTP_NO_OUTPUT_BUFFER, &bytes,
            WINHTTP_NO_HEADER_INDEX) ||
        GetLastError() != ERROR_INSUFFICIENT_BUFFER ||
        bytes < sizeof(wchar_t)) {
        setError(error, L"The HTTPS redirect has no valid destination.");
        return false;
    }
    std::wstring value(bytes / sizeof(wchar_t), L'\0');
    if (!WinHttpQueryHeaders(
            request, WINHTTP_QUERY_LOCATION,
            WINHTTP_HEADER_NAME_BY_INDEX, value.data(), &bytes,
            WINHTTP_NO_HEADER_INDEX)) {
        setError(error, L"Windows could not read the HTTPS redirect.");
        return false;
    }
    while (!value.empty() && value.back() == L'\0') value.pop_back();
    if (value.empty()) {
        setError(error, L"The HTTPS redirect has no destination.");
        return false;
    }
    *location = std::move(value);
    return true;
}

std::wstring redirectUrl(const std::wstring &location,
                         const std::wstring &host, INTERNET_PORT port,
                         const std::wstring &resource) {
    if (location.find(L"://") != std::wstring::npos)
        return location;
    if (startsWith(location, L"//")) return L"https:" + location;

    std::wstring origin = L"https://" + host;
    if (port != INTERNET_DEFAULT_HTTPS_PORT)
        origin += L":" + std::to_wstring(port);
    if (!location.empty() && location.front() == L'/')
        return origin + location;

    std::wstring basePath = resource;
    const std::size_t query = basePath.find_first_of(L"?#");
    if (query != std::wstring::npos) basePath.resize(query);
    const std::size_t slash = basePath.rfind(L'/');
    if (slash == std::wstring::npos)
        basePath = L"/";
    else
        basePath.resize(slash + 1);
    if (basePath.empty() || basePath.front() != L'/')
        basePath.insert(basePath.begin(), L'/');
    return origin + basePath + location;
}

/* One request/redirect loop shared by GET, ranged GET, HEAD and the form
 * exchanges. `acceptPartial` is true only when the caller sent a Range
 * header, so a stray 206 on a plain request still fails loudly instead of
 * producing a truncated file. */
bool sendRequest(const std::wstring &url, const HttpExchange &exchange,
                 bool acceptPartial, InternetHandle *session,
                 InternetHandle *connection, InternetHandle *request,
                 HttpResponse *response, std::wstring *error) {
    if (!session || !connection || !request) {
        setError(error, L"The HTTPS request handles are unavailable.");
        return false;
    }
    if (response) *response = {};
    std::vector<std::wstring> collectedCookies;

    URL_COMPONENTS initialParts{};
    initialParts.dwStructSize = sizeof(initialParts);
    initialParts.dwSchemeLength = static_cast<DWORD>(-1);
    initialParts.dwHostNameLength = static_cast<DWORD>(-1);
    initialParts.dwUrlPathLength = static_cast<DWORD>(-1);
    initialParts.dwExtraInfoLength = static_cast<DWORD>(-1);
    if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0,
                         &initialParts) ||
        initialParts.nScheme != INTERNET_SCHEME_HTTPS ||
        !initialParts.dwHostNameLength) {
        setError(error, L"The download URL is not a valid HTTPS URL.");
        return false;
    }
    const std::wstring initialHost(initialParts.lpszHostName,
                                   initialParts.dwHostNameLength);
    if (!exchange.allowSternHosts && isBlockedSternHost(initialHost)) {
        setError(error, L"Gadget blocks connections to Stern-owned hosts.");
        return false;
    }

    session->reset(WinHttpOpen(
        kUserAgent, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session->value) {
        setError(error, L"Windows could not start the HTTPS client: " +
                            windowsError(GetLastError()));
        return false;
    }
    WinHttpSetTimeouts(session->value, 15000, 15000, 30000, 30000);

    const std::wstring sharedHeaders = joinHeaders(exchange.headers);
    std::vector<std::wstring> allHeaders = exchange.headers;
    allHeaders.insert(allHeaders.end(), exchange.originHeaders.begin(),
                      exchange.originHeaders.end());
    const std::wstring originHeaders = joinHeaders(allHeaders);

    std::wstring currentUrl = url;
    for (unsigned redirect = 0; redirect <= kMaximumRedirects; ++redirect) {
        URL_COMPONENTS parts{};
        parts.dwStructSize = sizeof(parts);
        parts.dwSchemeLength = static_cast<DWORD>(-1);
        parts.dwHostNameLength = static_cast<DWORD>(-1);
        parts.dwUrlPathLength = static_cast<DWORD>(-1);
        parts.dwExtraInfoLength = static_cast<DWORD>(-1);
        if (!WinHttpCrackUrl(
                currentUrl.c_str(), static_cast<DWORD>(currentUrl.size()), 0,
                &parts) ||
            parts.nScheme != INTERNET_SCHEME_HTTPS ||
            !parts.dwHostNameLength) {
            setError(error, L"The download URL is not a valid HTTPS URL.");
            return false;
        }
        const std::wstring host(parts.lpszHostName, parts.dwHostNameLength);
        if (!exchange.allowSternHosts && isBlockedSternHost(host)) {
            setError(error,
                     L"Gadget blocks connections to Stern-owned hosts.");
            return false;
        }
        std::wstring resource(parts.lpszUrlPath, parts.dwUrlPathLength);
        resource.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);
        if (resource.empty()) resource = L"/";

        connection->reset(
            WinHttpConnect(session->value, host.c_str(), parts.nPort, 0));
        if (!connection->value) {
            setError(error,
                     L"Windows could not connect to the update host: " +
                         windowsError(GetLastError()));
            return false;
        }
        request->reset(WinHttpOpenRequest(
            connection->value, exchange.verb.c_str(), resource.c_str(),
            nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
            WINHTTP_FLAG_SECURE));
        DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        DWORD disabledFeatures = WINHTTP_DISABLE_COOKIES;
        const bool onOrigin = sameHostIgnoringCase(host, initialHost);
        const std::wstring &headers = onOrigin ? originHeaders : sharedHeaders;
        const wchar_t *headerText =
            headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headers.c_str();
        const DWORD headerLength = static_cast<DWORD>(headers.size());
        /* A body is only sent on the first hop; a redirect after a form
         * post is a GET of the destination, never a second submission. */
        const bool sendBody = redirect == 0 && !exchange.body.empty();
        void *bodyData = sendBody
            ? const_cast<char *>(exchange.body.data())
            : WINHTTP_NO_REQUEST_DATA;
        const DWORD bodyLength =
            sendBody ? static_cast<DWORD>(exchange.body.size()) : 0;
        if (!request->value ||
            !WinHttpSetOption(request->value, WINHTTP_OPTION_REDIRECT_POLICY,
                              &redirectPolicy, sizeof(redirectPolicy)) ||
            (exchange.manageCookiesManually &&
             !WinHttpSetOption(request->value, WINHTTP_OPTION_DISABLE_FEATURE,
                               &disabledFeatures,
                               sizeof(disabledFeatures))) ||
            !WinHttpSendRequest(request->value, headerText, headerLength,
                                bodyData, bodyLength, bodyLength, 0) ||
            !WinHttpReceiveResponse(request->value, nullptr)) {
            setError(error, L"The HTTPS request failed: " +
                                windowsError(GetLastError()));
            return false;
        }

        DWORD status = 0;
        DWORD statusSize = sizeof(status);
        if (!WinHttpQueryHeaders(
                request->value,
                WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize,
                WINHTTP_NO_HEADER_INDEX)) {
            setError(error, L"Windows could not read the HTTPS status: " +
                                windowsError(GetLastError()));
            return false;
        }
        if (response) appendSetCookies(request->value, &collectedCookies);
        const bool redirecting =
            isRedirectStatus(status) && exchange.followRedirects;
        const bool accepted = status == kHttpOk ||
            (acceptPartial && status == kHttpPartialContent) ||
            (exchange.acceptAnyStatus && !redirecting);
        if (accepted) {
            fillResponse(request->value, status, response);
            if (response) {
                response->finalUrl = currentUrl;
                response->setCookies = std::move(collectedCookies);
            }
            return true;
        }
        if (!redirecting) {
            setError(error, L"The download host returned HTTP " +
                                std::to_wstring(status) + L".");
            return false;
        }
        if (redirect == kMaximumRedirects) {
            setError(error, L"The HTTPS request redirected too many times.");
            return false;
        }
        std::wstring location;
        if (!redirectLocation(request->value, &location, error)) return false;
        currentUrl = redirectUrl(location, host, parts.nPort, resource);
    }
    setError(error, L"The HTTPS request redirected too many times.");
    return false;
}

}  // namespace

void setError(std::wstring *out, const std::wstring &message) {
    if (out) *out = message;
}

bool queryHeader(HINTERNET request, const wchar_t *name,
                 std::wstring *value) {
    if (!request || !name) return false;
    return readHeader(request, WINHTTP_QUERY_CUSTOM, name, value);
}

bool openRequest(const std::wstring &url, InternetHandle *session,
                 InternetHandle *connection, InternetHandle *request,
                 std::wstring *error) {
    return sendRequest(url, HttpExchange{}, false, session, connection,
                       request, nullptr, error);
}

bool openRequest(const std::wstring &url,
                 const std::vector<std::wstring> &extraHeaders,
                 InternetHandle *session, InternetHandle *connection,
                 InternetHandle *request, HttpResponse *response,
                 std::wstring *error) {
    HttpExchange get;
    get.headers = extraHeaders;
    return sendRequest(url, get, containsRangeHeader(extraHeaders), session,
                       connection, request, response, error);
}

bool exchange(const std::wstring &url, const HttpExchange &exchange,
              InternetHandle *session, InternetHandle *connection,
              InternetHandle *request, HttpResponse *response,
              std::wstring *error) {
    if (exchange.verb.empty()) {
        setError(error, L"The HTTPS request has no verb.");
        return false;
    }
    return sendRequest(url, exchange, containsRangeHeader(exchange.headers),
                       session, connection, request, response, error);
}

bool readBody(HINTERNET request, std::uint64_t maximumBytes,
              std::string *bytes, std::wstring *error) {
    if (!bytes || !request) {
        setError(error, L"The HTTPS response has nowhere to go.");
        return false;
    }
    bytes->clear();
    std::array<char, 64 * 1024> buffer{};
    while (true) {
        DWORD read = 0;
        if (!readChunk(request, &buffer, &read, error)) return false;
        if (!read) break;
        if (bytes->size() > maximumBytes - read) {
            setError(error, L"The HTTPS response exceeds its size limit.");
            bytes->clear();
            return false;
        }
        bytes->append(buffer.data(), read);
    }
    if (error) error->clear();
    return true;
}

bool probeResource(const std::wstring &url, ResourceInfo *info,
                   std::wstring *error) {
    if (!info) {
        setError(error, L"The resource probe has nowhere to report to.");
        return false;
    }
    *info = {};
    InternetHandle session, connection, request;
    HttpResponse response;
    HttpExchange head;
    head.verb = L"HEAD";
    if (!sendRequest(url, head, false, &session, &connection, &request,
                     &response, error))
        return false;
    info->status = response.status;
    info->contentLength = response.contentLength;
    info->acceptsRanges = response.acceptsRanges;
    info->sha1Hex = response.sha1Hex;
    if (error) error->clear();
    return true;
}

bool readChunk(HINTERNET request, std::array<char, 64 * 1024> *buffer,
               DWORD *read, std::wstring *error) {
    if (WinHttpReadData(request, buffer->data(),
                        static_cast<DWORD>(buffer->size()), read))
        return true;
    setError(error, L"The update download was interrupted: " +
                        windowsError(GetLastError()));
    return false;
}

}  // namespace kiki::native::download_detail
