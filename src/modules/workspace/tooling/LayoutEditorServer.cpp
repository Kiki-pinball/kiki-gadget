#include "LayoutViewActions.h"
#include "LayoutEditorServer.h"

#include <winsock2.h>
#include <ws2tcpip.h>

#include <algorithm>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>

namespace kiki::native::layout_editor_server {
namespace {

constexpr size_t kMaxRequest = 8 * 1024 * 1024;

std::string percentDecode(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '%' && i + 2 < text.size()) {
            auto hex = [](char c) -> int {
                if (c >= '0' && c <= '9') return c - '0';
                if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                return -1;
            };
            const int hi = hex(text[i + 1]);
            const int lo = hex(text[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out.push_back(char((hi << 4) | lo));
                i += 2;
                continue;
            }
        }
        out.push_back(text[i] == '+' ? ' ' : text[i]);
    }
    return out;
}

std::string queryParameter(std::string_view query, std::string_view key) {
    size_t start = 0;
    while (start <= query.size()) {
        size_t amp = query.find('&', start);
        std::string_view pair = query.substr(
            start, amp == std::string_view::npos ? std::string_view::npos
                                                 : amp - start);
        size_t equals = pair.find('=');
        if (equals != std::string_view::npos &&
            pair.substr(0, equals) == key)
            return percentDecode(pair.substr(equals + 1));
        if (amp == std::string_view::npos) break;
        start = amp + 1;
    }
    return {};
}

std::string mimeFor(const std::string &name) {
    auto ends = [&](const char *suffix) {
        const size_t len = std::char_traits<char>::length(suffix);
        return name.size() >= len &&
               name.compare(name.size() - len, len, suffix) == 0;
    };
    if (ends(".html")) return "text/html; charset=utf-8";
    if (ends(".js")) return "application/javascript; charset=utf-8";
    if (ends(".css")) return "text/css; charset=utf-8";
    if (ends(".png")) return "image/png";
    return "application/octet-stream";
}

struct Response {
    int status = 200;
    std::string contentType = "application/json; charset=utf-8";
    std::string body;
};

Response jsonError(int status, const std::string &message) {
    Response response;
    response.status = status;
    response.body = "{\"error\":\"";
    for (char c : message) {
        if (c == '"' || c == '\\') response.body.push_back('\\');
        response.body.push_back(c);
    }
    response.body += "\"}";
    return response;
}

bool recvRequest(SOCKET socket, std::string *request, const std::atomic<bool> &running) {
    char buffer[16384];
    size_t headerEnd = std::string::npos;
    auto deadline = GetTickCount64() + 2000;
    while (running.load()) {
        if (headerEnd == std::string::npos)
            headerEnd = request->find("\r\n\r\n");
        if (headerEnd != std::string::npos) {
            // Determine Content-Length and whether the body is complete.
            std::string lowered = request->substr(0, headerEnd);
            std::transform(lowered.begin(), lowered.end(), lowered.begin(),
                           [](unsigned char c) { return char(std::tolower(c)); });
            size_t at = lowered.find("content-length:");
            size_t expected = 0;
            if (at != std::string::npos)
                expected = size_t(std::strtoul(lowered.c_str() + at + 15, nullptr, 10));
            if (expected > kMaxRequest || headerEnd + 4 > kMaxRequest - expected) return false;
            if (request->size() >= headerEnd + 4 + expected) return true;
        }
        if (request->size() > kMaxRequest) return false;
        const int got = recv(socket, buffer, sizeof(buffer), 0);
        if (got == SOCKET_ERROR && WSAGetLastError() == WSAETIMEDOUT &&
            GetTickCount64() < deadline) continue;
        if (got <= 0) return false;
        request->append(buffer, size_t(got));
        deadline = GetTickCount64() + 2000;
    }
    return false;
}

void sendResponse(SOCKET socket, const Response &response) {
    static const char *phrases[] = {"OK", "Bad Request", "Not Found",
                                    "Forbidden", "Internal Server Error"};
    const char *phrase = "OK";
    switch (response.status) {
        case 400: phrase = phrases[1]; break;
        case 404: phrase = phrases[2]; break;
        case 403: phrase = phrases[3]; break;
        case 500: phrase = phrases[4]; break;
        case 429: phrase = "Too Many Requests"; break;
        case 503: phrase = "Service Unavailable"; break;
        default: break;
    }
    std::string head = "HTTP/1.1 " + std::to_string(response.status) + " " +
                       phrase + "\r\n";
    head += "Content-Type: " + response.contentType + "\r\n";
    head += "Content-Length: " + std::to_string(response.body.size()) + "\r\n";
    head += "Cache-Control: no-store\r\n";
    head += "Connection: close\r\n\r\n";
    send(socket, head.data(), int(head.size()), 0);
    size_t sent = 0;
    while (sent < response.body.size()) {
        const int chunk = send(socket, response.body.data() + sent,
                               int(std::min<size_t>(response.body.size() - sent,
                                                    1 << 20)),
                               0);
        if (chunk <= 0) break;
        sent += size_t(chunk);
    }
}

}  // namespace

struct Server::Connection {
    SOCKET socket = INVALID_SOCKET;
    std::mutex mutex;
    std::atomic<bool> finished{false};
    std::thread worker;
};

void Server::resetView(const std::string &window) {
    std::lock_guard<std::mutex> lock(viewMutex_);
    views_[window] = {};
}

void Server::publishViewState(std::string state, const std::string &window) {
    std::lock_guard<std::mutex> lock(viewMutex_);
    views_[window].state = std::move(state);
}

bool Server::viewRequested(const std::string &window) const {
    std::lock_guard<std::mutex> lock(viewMutex_);
    const auto found = views_.find(window);
    const auto at = found == views_.end() ? 0 : found->second.requestedAt;
    return at && GetTickCount64() - at < 1500;
}

std::vector<std::string> Server::takeViewActions(const std::string &window) {
    std::lock_guard<std::mutex> lock(viewMutex_);
    std::vector<std::string> actions;
    const auto found = views_.find(window);
    if (found != views_.end()) actions.swap(found->second.actions);
    return actions;
}

Server::~Server() { stop(); }

bool Server::start(int preferredPort, std::wstring *error) {
    if (running_) return true;
    {
        const std::lock_guard<std::mutex> lock(viewMutex_);
        views_.clear();
        views_[""] = {};
    }
    connections_.reserve(32);
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) {
        if (error) *error = L"Windows Sockets could not start.";
        return false;
    }
    winsock_ = true;
    SOCKET listener = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listener == INVALID_SOCKET) {
        if (error) *error = L"The layout editor could not open a socket.";
        WSACleanup();
        winsock_ = false;
        return false;
    }
    auto bindPort = [&](int port) {
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        address.sin_port = htons(u_short(port));
        return ::bind(listener, reinterpret_cast<sockaddr *>(&address),
                      sizeof(address)) == 0;
    };
    if (!bindPort(preferredPort) && !bindPort(0)) {
        if (error) *error = L"The layout editor could not bind a local port.";
        closesocket(listener);
        WSACleanup();
        winsock_ = false;
        return false;
    }
    if (listen(listener, 16) == SOCKET_ERROR) {
        if (error) *error = L"The layout editor could not listen locally.";
        closesocket(listener);
        WSACleanup();
        winsock_ = false;
        return false;
    }
    sockaddr_in bound{};
    int length = sizeof(bound);
    getsockname(listener, reinterpret_cast<sockaddr *>(&bound), &length);
    port_ = int(ntohs(bound.sin_port));
    listen_ = listener;
    running_ = true;
    accept_ = std::thread(&Server::acceptLoop, this);
    return true;
}

void Server::stop() {
    if (!running_ && listen_ == ~0ull) {
        if (winsock_) { WSACleanup(); winsock_ = false; }
        return;
    }
    running_ = false;
    const auto listener = listen_.exchange(~0ull);
    if (listener != ~0ull) closesocket(SOCKET(listener));
    if (accept_.joinable()) accept_.join();
    // Interrupt partial requests and finish every handler before the server's
    // store, asset provider or snapshot state can be destroyed.
    for (const auto &connection : connections_) {
        const std::lock_guard<std::mutex> lock(connection->mutex);
        if (connection->socket != INVALID_SOCKET) shutdown(connection->socket, SD_BOTH);
    }
    for (const auto &connection : connections_)
        if (connection->worker.joinable()) connection->worker.join();
    connections_.clear();
    if (winsock_) { WSACleanup(); winsock_ = false; }
}

void Server::acceptLoop() {
    while (running_) {
        SOCKET client = accept(SOCKET(listen_.load()), nullptr, nullptr);
        if (client == INVALID_SOCKET) {
            if (!running_) break;
            continue;
        }
        if (!running_) { closesocket(client); break; }
        for (auto entry = connections_.begin(); entry != connections_.end();) {
            if (!(*entry)->finished.load()) { ++entry; continue; }
            (*entry)->worker.join();
            entry = connections_.erase(entry);
        }
        const DWORD readSlice = 50, writeTimeout = 2000;
        setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char *>(&readSlice), sizeof(readSlice));
        setsockopt(client, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char *>(&writeTimeout), sizeof(writeTimeout));
        if (connections_.size() >= 32) {
            sendResponse(client, jsonError(503, "too many active tool requests"));
            closesocket(client);
            continue;
        }
        auto connection = std::make_shared<Connection>();
        connection->socket = client;
        try {
            connection->worker = std::thread([this, connection] {
                try { serve(static_cast<unsigned long long>(connection->socket)); }
                catch (...) { /* A failed request must not terminate Gadget. */ }
                {
                    const std::lock_guard<std::mutex> lock(connection->mutex);
                    closesocket(connection->socket);
                    connection->socket = INVALID_SOCKET;
                }
                connection->finished = true;
            });
        } catch (...) { closesocket(client); continue; }
        connections_.push_back(std::move(connection));
    }
}

void Server::serve(unsigned long long connection) {
    const SOCKET socket = SOCKET(connection);
    std::string request;
    Response response;
    if (!recvRequest(socket, &request, running_)) {
        if (!running_) return;
        response = jsonError(400, "the request could not be read");
        sendResponse(socket, response);
        return;
    }
    const size_t lineEnd = request.find("\r\n");
    const std::string requestLine = request.substr(0, lineEnd);
    const size_t firstSpace = requestLine.find(' ');
    const size_t secondSpace = requestLine.find(' ', firstSpace + 1);
    const std::string method = requestLine.substr(0, firstSpace);
    std::string target = requestLine.substr(firstSpace + 1,
                                            secondSpace - firstSpace - 1);
    std::string path = target;
    std::string query;
    if (size_t q = target.find('?'); q != std::string::npos) {
        path = target.substr(0, q);
        query = target.substr(q + 1);
    }

    auto *store = store_.load();
    if (method == "GET") {
        std::string assetName;
        if (path == "/" || path == "/index.html")
            assetName = "editor.html";
        else if (path.rfind("/static/", 0) == 0)
            assetName = "static/" + path.substr(std::char_traits<char>::length("/static/"));
        if (!assetName.empty()) {
            std::string bytes, contentType;
            if (assets_ && assets_(assetName, &bytes, &contentType)) {
                response.status = 200;
                response.contentType = contentType.empty() ? mimeFor(assetName)
                                                           : contentType;
                response.body = std::move(bytes);
            } else {
                response = jsonError(404, "not found");
            }
        } else if (path == "/api/view-state") {
            std::lock_guard<std::mutex> lock(viewMutex_);
            const auto found = views_.find(queryParameter(query, "window"));
            if (found == views_.end()) response = jsonError(404, "that tool window is not open");
            else {
                found->second.requestedAt = GetTickCount64();
                response.body = found->second.state;
            }
        } else if (store && path == "/api/session") {
            response.body = store->sessionJson();
        } else if (store && path == "/api/bundle") {
            auto payload = store->bundleJson(queryParameter(query, "game"));
            if (payload) response.body = std::move(*payload);
            else response = jsonError(404, "there is no bundle for that game");
        } else if (store && path == "/api/artwork") {
            const std::string game = queryParameter(query, "game");
            const int overlay = std::atoi(queryParameter(query, "overlay").c_str());
            auto bytes = store->artworkBytes(game, overlay, queryParameter(query, "manual") == "1");
            if (bytes) {
                response.contentType = "image/png";
                response.body = std::move(*bytes);
            } else {
                response = jsonError(404, "that surface has no artwork in the bundle");
            }
        } else {
            response = jsonError(404, "not found");
        }
    } else if (method == "POST" && store && path == "/api/diagram" && drawing_) {
        auto headers = request.substr(0, request.find("\r\n\r\n")) + "\r\n";
        std::transform(headers.begin(), headers.end(), headers.begin(),
                       [](unsigned char c) { return char(std::tolower(c)); });
        const auto origin = "\r\norigin: http://127.0.0.1:" + std::to_string(port_) + "\r\n";
        if (headers.find(origin) == std::string::npos ||
            headers.find("\r\nx-kiki-diagram: 1\r\n") == std::string::npos) {
            response = jsonError(403, "Use Playfield Tools to request a manual.");
        } else {
            // Queue only diagram workers. Live device requests stay independent.
            std::lock_guard<std::mutex> lock(drawingMutex_);
            if (!running_) return;
            const auto error = drawing_(queryParameter(query, "game"), running_);
            if (error.empty()) response.body = "{}";
            else response = jsonError(400, error);
        }
    } else if (method == "POST" && path == "/api/view-action") {
        std::string headers = request.substr(0, request.find("\r\n\r\n"));
        std::transform(headers.begin(), headers.end(), headers.begin(),
                       [](unsigned char c) { return char(std::tolower(c)); });
        const auto origin = headers.find("\r\norigin:");
        if (origin != std::string::npos) {
            const auto end = headers.find("\r\n", origin + 2);
            const auto value = headers.substr(origin + 9, end - origin - 9);
            const auto expected = " http://127.0.0.1:" + std::to_string(port_);
            if (value != expected) {
                sendResponse(socket, jsonError(403, "view actions must come from this Gadget page"));
                return;
            }
        }
        const std::string action = queryParameter(query, "action");
        if (!layout_editor::validViewAction(action)) {
            response = jsonError(400, "unknown view action");
        } else {
            std::lock_guard<std::mutex> lock(viewMutex_);
            const auto found = views_.find(queryParameter(query, "window"));
            if (found == views_.end()) response = jsonError(404, "that tool window is not open");
            else if (found->second.actions.size() < 32) {
                found->second.actions.push_back(action);
                found->second.requestedAt = GetTickCount64();
                response.body = "{}";
            } else response = jsonError(429, "tool actions are busy; please try again");
        }
    } else if (method == "POST" && store && path == "/api/save") {
        std::string body;
        if (size_t split = request.find("\r\n\r\n"); split != std::string::npos)
            body = request.substr(split + 4);
        // The body carries {game, overlays}. Read the game id with a light
        // scan so the store can address the model; the store re-parses the
        // rest of the body for the edits.
        std::string model;
        if (size_t at = body.find("\"game\""); at != std::string::npos) {
            size_t colon = body.find(':', at);
            size_t open = body.find('"', colon);
            size_t close = open == std::string::npos ? std::string::npos
                                                     : body.find('"', open + 1);
            if (open != std::string::npos && close != std::string::npos)
                model = body.substr(open + 1, close - open - 1);
        }
        if (model.empty()) {
            response = jsonError(400, "the save request named no game");
        } else {
            playfield_bundles::SaveResult saved = store->save(model, body);
            if (!saved.ok) {
                response = jsonError(saved.error.find("cannot write") !=
                                             std::string::npos
                                         ? 403
                                         : 400,
                                     saved.error);
            } else {
                std::string written;
                if (saved.changed) {
                    // The written path, as a JSON string, for the page's note.
                    written = "\"";
                    for (wchar_t wc : saved.writtenPath) {
                        if (wc == L'\\' || wc == L'"') written.push_back('\\');
                        if (wc < 128) written.push_back(char(wc));
                    }
                    written += "\"";
                }
                response.body = std::string("{\"unchanged\":") +
                                (saved.changed ? "false" : "true") +
                                ",\"written\":[" + written + "]}";
            }
        }
    } else {
        response = jsonError(404, "not found");
    }

    sendResponse(socket, response);
}

}  // namespace kiki::native::layout_editor_server
