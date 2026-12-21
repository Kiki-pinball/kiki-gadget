#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "RemoteSession.h"

#include "RemoteProtocolFields.h"

#include <winsock2.h>
#include <ws2tcpip.h>

#include <array>
#include <chrono>

namespace kiki::native::remote {
namespace {

// select waits only on the connection thread. Keep the control socket
// nonblocking for its entire published lifetime, including explicit sends.
int waitSocket(SOCKET socket, bool writing) {
    fd_set ready, failed;
    FD_ZERO(&ready);
    FD_ZERO(&failed);
    FD_SET(socket, &ready);
    FD_SET(socket, &failed);
    timeval slice{0, 20000};
    const int count = select(0, writing ? nullptr : &ready, writing ? &ready : nullptr,
                             &failed, &slice);
    if (count <= 0) return count;
    return FD_ISSET(socket, &failed) ? SOCKET_ERROR : 1;
}

template<class Current>
bool connectLoopback(SOCKET socket, std::uint16_t port, Current current) {
    u_long nonblocking = 1;
    if (ioctlsocket(socket, FIONBIO, &nonblocking) == SOCKET_ERROR) return false;
    sockaddr_in endpoint{};
    endpoint.sin_family = AF_INET;
    endpoint.sin_port = htons(port);
    endpoint.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(socket, reinterpret_cast<sockaddr *>(&endpoint), sizeof(endpoint)) == 0)
        return true;
    if (WSAGetLastError() != WSAEWOULDBLOCK) return false;
    const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(1);
    while (current() && std::chrono::steady_clock::now() < limit) {
        const int status = waitSocket(socket, true);
        if (status == SOCKET_ERROR) return false;
        if (!status) continue;
        int error = 0, length = sizeof(error);
        return getsockopt(socket, SOL_SOCKET, SO_ERROR,
                          reinterpret_cast<char *>(&error), &length) == 0 && !error;
    }
    return false;
}

}  // namespace

bool Session::acceptLine(const Connection &connection, std::string_view line) {
    json::Value message;
    std::string parseError;
    if (!json::parse(line, &message, &parseError, detail::kMaximumLineBytes) ||
        !message.isObject() || !current(connection)) return false;
    if (detail::fieldString(message, "type") == L"runtime_response") {
        {
            std::lock_guard lock(snapshotMutex_);
            if (!current(connection) || !snapshot_.connected || socket_ == noSocket) return false;
        }
        handleRuntimeResponse(message);
        return true;
    }
    std::lock_guard lock(snapshotMutex_);
    if (!current(connection) || socket_ == noSocket) return false;
    const auto before = snapshot_.sessionGeneration;
    std::wstring error;
    if (!detail::applyServerMessage(message, &snapshot_, &error) || !snapshot_.connected) {
        if (error.empty()) error = snapshot_.status;
        retireLocked(error.c_str());
        return false;
    }
    // A new hello or a resynchronization may reuse the same TCP connection.
    if (snapshot_.sessionGeneration != before)
        cancelPendingLocked(L"The VPX session changed during the request.");
    return true;
}

void Session::run(const Connection &connection) {
    WSADATA data{};
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) {
        setStatus(connection, L"Windows sockets could not start.");
        return;
    }
    bool everConnected = false;
    int initialAttempts = 4;
    bool waitingAnnounced = false;
    const auto keepTrying = [&] {
        return connection.keepWaiting ? connection.keepWaiting() : initialAttempts-- > 0;
    };
    const auto active = [&] { return current(connection); };
    const auto retry = [&] {
        std::unique_lock lock(snapshotMutex_);
        workerReady_.wait_for(lock, std::chrono::seconds(1), [&] { return !active(); });
    };
    while (active() && (everConnected || keepTrying())) {
        SOCKET socket = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (socket == INVALID_SOCKET) break;
        if (!connectLoopback(socket, connection.port, active)) {
            closesocket(socket);
            if (!everConnected && !waitingAnnounced) {
                waitingAnnounced = true;
                setStatus(connection, L"Waiting for a VPX Kiki session...");
            }
            retry();
            continue;
        }
        {
            std::lock_guard lock(snapshotMutex_);
            if (active()) socket_ = static_cast<std::uintptr_t>(socket);
        }
        setStatus(connection, L"Connected; validating Kiki handshake...");
        std::string buffer;
        std::array<char, 8192> chunk{};
        bool valid = true, validated = false;
        const auto helloDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (active() && valid && serviceDiagnostics(connection)) {
            // Accepting the TCP connection alone is not a handshake. A silent
            // listener must not keep a manual attach or a managed launch alive.
            if (!validated && std::chrono::steady_clock::now() >= helloDeadline) break;
            const int readable = waitSocket(socket, false);
            if (readable == SOCKET_ERROR) break;
            if (!readable) continue;
            const int received = recv(
                socket, chunk.data(), static_cast<int>(chunk.size()), 0);
            if (received == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK) continue;
            if (received <= 0) break;
            buffer.append(chunk.data(), static_cast<std::size_t>(received));
            std::size_t offset = 0, newline;
            while (active() && (newline = buffer.find('\n', offset)) != std::string::npos) {
                const auto length = newline - offset;
                if (length > detail::kMaximumLineBytes ||
                    (length && !acceptLine(connection, std::string_view(buffer).substr(offset, length)))) {
                    valid = false;
                    break;
                }
                if (length) validated = everConnected = true;
                offset = newline + 1;
            }
            buffer.erase(0, offset);
            if (buffer.size() > detail::kMaximumLineBytes) break;
        }
        {
            std::lock_guard lock(snapshotMutex_);
            if (active() && socket_ != noSocket)
                retireLocked(L"The VPX control link closed.");
        }
        // Retirement is serialized with send. The worker alone owns close,
        // even when stop and a subsequent start occur in the same UI tick.
        closesocket(socket);
        if (active()) {
            setStatus(connection, everConnected
                ? L"VPX link lost; reconnecting..."
                : L"No compatible VPX Kiki session answered.");
            retry();
        }
    }
    if (active() && !everConnected)
        setStatus(connection, (connection.keepWaiting
                       ? L"VPX closed before a Kiki session answered at 127.0.0.1:"
                       : L"No Kiki engine answered at 127.0.0.1:") +
                  std::to_wstring(connection.port) + L".");
    WSACleanup();
}

}  // namespace kiki::native::remote
