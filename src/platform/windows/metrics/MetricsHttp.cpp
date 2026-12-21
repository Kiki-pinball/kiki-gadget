#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <windows.h>
#include "MetricsHttp.h"
#include "modules/diagnostics/performance/PerformanceService.h"
#include <algorithm>
#include <sstream>
#include <map>

namespace kiki::performance {
std::string embeddedPerformanceAsset(const wchar_t *name) {
    HRSRC resource = FindResourceW(nullptr, name, MAKEINTRESOURCEW(10));
    if (!resource) return {};
    const DWORD size = SizeofResource(nullptr, resource);
    const auto bytes = static_cast<const char *>(LockResource(LoadResource(nullptr, resource)));
    return bytes ? std::string(bytes, size) : std::string{};
}
void serveMetricsRequest(std::uintptr_t raw, unsigned port, const std::string &token, Service &service) {
    SOCKET socket = static_cast<SOCKET>(raw);
    const DWORD timeout = 300;
    setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char *>(&timeout), sizeof(timeout));
    setsockopt(socket, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char *>(&timeout), sizeof(timeout));
    std::string request;
    char buffer[2048];
    const auto requestDeadline = GetTickCount64() + 1000;
    while (request.find("\r\n\r\n") == request.npos && request.size() < 8192 &&
           GetTickCount64() < requestDeadline) {
        const int count = recv(socket, buffer, sizeof(buffer), 0);
        if (count <= 0) return;
        request.append(buffer, count);
    }
    Reply reply{400, "text/plain", "Invalid request"};
    std::istringstream input(request);
    std::string method, path, version, line;
    input >> method >> path >> version;
    std::getline(input, line);
    std::map<std::string, std::string> headers;
    while (std::getline(input, line) && line != "\r") {
        const auto colon = line.find(':');
        if (colon == line.npos) continue;
        auto key = line.substr(0, colon), value = line.substr(colon + 1);
        std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) { return std::tolower(c); });
        const auto start = value.find_first_not_of(" \t");
        value = start == value.npos ? "" : value.substr(start);
        if (!value.empty() && value.back() == '\r') value.pop_back();
        headers[key] = value;
    }
    const auto host = "127.0.0.1:" + std::to_string(port), prefix = "/" + token + "/";
    if (request.find("\r\n\r\n") == request.npos) reply.status = 431;
    else if (headers["host"] != host || path.rfind(prefix, 0) != 0 ||
             (!headers["origin"].empty() && headers["origin"] != "http://" + host)) {
        reply = {403, "text/plain", "Forbidden"};
    } else if (method == "POST" && (headers["x-kiki-metrics"] != token || headers["origin"] != "http://" + host)) {
        reply = {403, "text/plain", "Forbidden"};
    } else {
        const auto route = path.substr(prefix.size());
        if (method == "GET" && (route.empty() || route == "index.html"))
            reply = {200, "text/html; charset=utf-8", embeddedPerformanceAsset(L"KIKI_PERFORMANCE_HTML")};
        else if (method == "GET" && route == "performance.js")
            reply = {200, "text/javascript; charset=utf-8", embeddedPerformanceAsset(L"KIKI_PERFORMANCE_JS")};
        else if (method == "GET" && route == "performance.css")
            reply = {200, "text/css; charset=utf-8", embeddedPerformanceAsset(L"KIKI_PERFORMANCE_CSS")};
        else reply = service.request(method, route);
    }
    const std::string header = "HTTP/1.1 " + std::to_string(reply.status) + " Response\r\nContent-Type: " + reply.type +
        "\r\nContent-Length: " + std::to_string(reply.body.size()) +
        "\r\nCache-Control: no-store\r\nConnection: close\r\nX-Content-Type-Options: nosniff"
        "\r\nReferrer-Policy: no-referrer\r\nContent-Security-Policy: default-src 'self'; script-src 'self'; "
        "style-src 'self' 'unsafe-inline'; connect-src 'self'; frame-ancestors 'none'; base-uri 'none'\r\n\r\n";
    const auto response = header + reply.body;
    std::size_t sent = 0;
    const auto sendDeadline = GetTickCount64() + 2000;
    while (sent < response.size() && GetTickCount64() < sendDeadline) {
        const int count = send(socket, response.data() + sent,
            static_cast<int>(std::min<std::size_t>(65536, response.size() - sent)), 0);
        if (count <= 0) break;
        sent += count;
    }
}
} // namespace kiki::performance
