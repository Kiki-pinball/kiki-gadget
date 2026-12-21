#pragma once

#include <windows.h>
#include <winhttp.h>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace kiki::native::download_detail {

struct InternetHandle {
    HINTERNET value = nullptr;
    InternetHandle() = default;
    InternetHandle(const InternetHandle &) = delete;
    InternetHandle &operator=(const InternetHandle &) = delete;
    ~InternetHandle() { reset(); }

    void reset(HINTERNET next = nullptr) {
        if (value) WinHttpCloseHandle(value);
        value = next;
    }
};

/* The final response after redirects, with the headers the resumable
 * downloader needs. String members stay empty when the header was absent. */
struct HttpResponse {
    DWORD status = 0;
    bool hasContentLength = false;
    std::uint64_t contentLength = 0;  // body length of this response only
    std::wstring contentRange;        // raw "bytes start-end/total" text
    bool acceptsRanges = false;       // "Accept-Ranges: bytes" was present
    std::string sha1Hex;              // x-bz-info-large_file_sha1 when present
    std::wstring contentType;         // raw Content-Type of the final hop
    std::wstring contentDisposition;  // raw Content-Disposition, if any
    std::wstring finalUrl;            // the URL that produced this response
    /* Every Set-Cookie header seen on any hop, in arrival order. Redirect
     * hops matter: a sign-in form answers with 302 and the session cookies
     * ride on that redirect, not on the page it points to. */
    std::vector<std::wstring> setCookies;
};

/* A request beyond the plain GET the downloaders use: a verb, an optional
 * body, headers that must not travel past the first host, and control over
 * redirects and non-200 answers. Existing callers keep the GET helpers
 * below; this shape exists for form sign-ins and cookie-authenticated
 * downloads. */
struct HttpExchange {
    std::wstring verb = L"GET";
    /* Sent on every hop, like a Range header. */
    std::vector<std::wstring> headers;
    /* Sent only while the request stays on the original host. Cookies go
     * here so a redirect to a CDN or another site never receives them. */
    std::vector<std::wstring> originHeaders;
    /* Request body for POST; the caller supplies the Content-Type header. */
    std::string body;
    bool followRedirects = true;
    /* When true any final status is reported through HttpResponse::status
     * instead of failing, so a caller can read a 302 or a 403 itself. */
    bool acceptAnyStatus = false;
    /* WinHTTP keeps a cookie jar per session and would silently add cookies
     * from an earlier hop; a caller that manages its own jar turns that off. */
    bool manageCookiesManually = false;
    /* Reserved for explicit user actions that read a fixed Stern public
     * page. The default remains deny-by-host for every updater request. */
    bool allowSternHosts = false;
};

/* What a HEAD probe learned about a resource without downloading it. */
struct ResourceInfo {
    DWORD status = 0;
    std::uint64_t contentLength = 0;
    bool acceptsRanges = false;
    std::string sha1Hex;  // x-bz-info-large_file_sha1 when present
};

/* What every Gadget request calls itself. The one HTTP client serves the
 * update feed, the spreadsheet, Google Drive and the forum download flows.
 * Browser-shaped and honest on purpose: on 2026-09-18 Cloudflare in front
 * of VPForums answered a login POST claiming to be Chrome, from WinHTTP's
 * TLS stack, with its block page, while the bare platform token passed. A
 * tool-like name is what forums treat as a leech; a borrowed browser name
 * is what the edge treats as impersonation. */
inline constexpr wchar_t kUserAgent[] = L"Mozilla/5.0 (Windows NT 10.0; Win64; x64)";

void setError(std::wstring *out, const std::wstring &message);
bool openRequest(const std::wstring &url, InternetHandle *session,
                 InternetHandle *connection, InternetHandle *request,
                 std::wstring *error);
/* Sends a GET with extra request headers (each as "Name: value", no CRLF).
 * A 206 counts as success only when one of the headers is a Range header;
 * a 200 is always success. `response` may be null. */
bool openRequest(const std::wstring &url,
                 const std::vector<std::wstring> &extraHeaders,
                 InternetHandle *session, InternetHandle *connection,
                 InternetHandle *request, HttpResponse *response,
                 std::wstring *error);
bool probeResource(const std::wstring &url, ResourceInfo *info,
                   std::wstring *error);
/* Sends an HttpExchange and leaves the final response open on `request`
 * for readChunk/readBody. `response` may be null. */
bool exchange(const std::wstring &url, const HttpExchange &exchange,
              InternetHandle *session, InternetHandle *connection,
              InternetHandle *request, HttpResponse *response,
              std::wstring *error);
/* Reads the whole response body into memory, failing past maximumBytes. An
 * empty body is not an error here; form posts legitimately answer with
 * nothing but a redirect. */
bool readBody(HINTERNET request, std::uint64_t maximumBytes,
              std::string *bytes, std::wstring *error);
/* Reads one response header by name (WINHTTP_QUERY_CUSTOM). Returns false
 * when the header is absent or unreadable; `value` is then left empty. */
bool queryHeader(HINTERNET request, const wchar_t *name, std::wstring *value);
bool readChunk(HINTERNET request, std::array<char, 64 * 1024> *buffer,
               DWORD *read, std::wstring *error);

}  // namespace kiki::native::download_detail
