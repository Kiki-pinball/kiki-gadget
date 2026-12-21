#include "VpmuPrefix.h"
#include <chrono>
#include "../../../platform/ImportFile.h"

#ifdef _WIN32
#include "../../updates/download/WindowsHttpRequest.h"
#else
#include <curl/curl.h>
#include <memory>
#endif

namespace kiki::native::vpmu_support {
namespace {
struct Transfer {
    Prefix &bytes;
    const extract::ProgressCallback &progress;
    std::wstring &error;

    using Clock = std::chrono::steady_clock;
    Clock::time_point last = Clock::now();

    bool tick() {
        if (Clock::now() - last < std::chrono::milliseconds(200)) return true;
        last = Clock::now();
        return report(progress, bytes.size() * 65 / prefixBytes,
                      L"Downloading SPIKE 2 support from Stern", error);
    }
    bool append(const char *data, std::size_t size) {
        return appendChunk(bytes, data, size) && tick();
    }

#ifndef _WIN32
    bool rangeAccepted = false;
    static int poll(void *context, curl_off_t, curl_off_t, curl_off_t, curl_off_t) noexcept {
        try { return static_cast<Transfer *>(context)->tick() ? 0 : 1; }
        catch (...) { return 1; }
    }

    static size_t header(char *data, size_t size, size_t n, void *context) noexcept {
        auto &self = *static_cast<Transfer *>(context);
        const std::string_view line(data, size * n);
        if (line.substr(0, 5) == "HTTP/") self.rangeAccepted = false;
        if (line.size() >= 14 && curl_strnequal(data, "Content-Range:", 14)) {
            auto value = line.substr(14);
            while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) value.remove_prefix(1);
            while (!value.empty() && (value.back() == '\r' || value.back() == '\n')) value.remove_suffix(1);
            self.rangeAccepted = correctRange(206, value);
        }
        return size * n;
    }
    static size_t write(char *data, size_t size, size_t n, void *context) noexcept {
        auto &self = *static_cast<Transfer *>(context);
        try { return self.rangeAccepted && self.append(data, size * n) ? size * n : 0; }
        catch (...) { return 0; }
    }
#endif
};
}  // namespace

bool fetchPrefix(Prefix &bytes, const extract::ProgressCallback &progress, std::wstring &error) {
    bytes.clear();
    bytes.reserve(prefixBytes);
    Transfer transfer{bytes, progress, error};
    const auto range = "0-" + std::to_string(prefixBytes - 1);
    constexpr auto failed = L"Could not get the exact SPIKE 2 support range from Stern. "
                            L"Retry or choose a local Kiki SPIKE 2 ZIP.";
#ifdef _WIN32
    download_detail::InternetHandle session, connection, request;
    download_detail::HttpResponse response;
    download_detail::HttpExchange get;
    get.followRedirects = false;
    get.headers = {L"Range: bytes=" + wide(range)};
    if (!download_detail::exchange(wide(url), get, &session, &connection, &request, &response, &error))
        return false;
    if (!correctRange(response.status, utf8(response.contentRange)) ||
        (response.hasContentLength && response.contentLength != prefixBytes)) {
        error = failed;
        return false;
    }
    std::array<char, 65536> buffer{};
    DWORD count = 0;
    for (;;) {
        if (!download_detail::readChunk(request.value, &buffer, &count, &error)) return false;
        if (!count) break;
        if (!transfer.append(buffer.data(), count)) {
            if (error.empty()) error = failed;
            return false;
        }
    }
#else
    static const auto ready = curl_global_init(CURL_GLOBAL_DEFAULT);
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> handle(
        ready == CURLE_OK ? curl_easy_init() : nullptr, curl_easy_cleanup);
    auto *curl = handle.get();
    if (!curl) { error = failed; return false; }
    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_RANGE, range.c_str());
    curl_easy_setopt(curl, CURLOPT_MAXFILESIZE_LARGE, static_cast<curl_off_t>(prefixBytes));
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 20L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 30L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, &Transfer::poll);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &transfer);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, &Transfer::header);
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, &transfer);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, &Transfer::write);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &transfer);
    long status = 0;
    if (curl_easy_perform(curl) != CURLE_OK ||
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status) != CURLE_OK || status != 206) {
        if (error.empty()) error = failed;
        return false;
    }
#endif
    if (bytes.size() == prefixBytes) return true;
    error = failed;
    return false;
}

}  // namespace kiki::native::vpmu_support
