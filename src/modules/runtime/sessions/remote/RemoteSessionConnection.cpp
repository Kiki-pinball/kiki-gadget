#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "RemoteSession.h"

#include "RemoteProtocolFields.h"

#include <winsock2.h>
#include <ws2tcpip.h>

#include <array>

namespace kiki::native::remote {

void Session::run(std::uint16_t port,
                  FirstAnswerWait keepWaitingForFirstAnswer) {
    WSADATA data{};
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) {
        setStatus(L"Windows sockets could not start.");
        running_ = false;
        return;
    }
    bool everConnected = false;
    int initialAttempts = 4;
    bool waitingAnnounced = false;
    const auto keepTryingForFirstAnswer = [&] {
        if (keepWaitingForFirstAnswer) return keepWaitingForFirstAnswer();
        return initialAttempts-- > 0;
    };
    while (running_.load() && (everConnected || keepTryingForFirstAnswer())) {
        SOCKET socket = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (socket == INVALID_SOCKET) break;
        sockaddr_in endpoint{};
        endpoint.sin_family = AF_INET;
        endpoint.sin_port = htons(port);
        InetPtonW(AF_INET, L"127.0.0.1", &endpoint.sin_addr);
        if (connect(socket, reinterpret_cast<sockaddr *>(&endpoint),
                    sizeof(endpoint)) == SOCKET_ERROR) {
            closesocket(socket);
            // One status line per wait, however long VPX takes to load.
            if (!everConnected && !waitingAnnounced) {
                waitingAnnounced = true;
                setStatus(L"Waiting for a VPX Kiki session…");
            }
            for (int tick = 0; running_.load() && tick < 10; ++tick)
                Sleep(100);
            continue;
        }
        socket_.store(static_cast<std::uintptr_t>(socket));
        setStatus(L"Connected; validating Kiki handshake…");
        std::string buffer;
        std::array<char, 8192> chunk{};
        bool valid = true;
        while (running_.load() && valid) {
            const int received = recv(
                socket, chunk.data(), static_cast<int>(chunk.size()), 0);
            if (received <= 0) break;
            buffer.append(chunk.data(), static_cast<std::size_t>(received));
            if (buffer.size() > detail::kMaximumLineBytes) {
                valid = false;
                break;
            }
            std::size_t newline = 0;
            while ((newline = buffer.find('\n')) != std::string::npos) {
                const std::string line = buffer.substr(0, newline);
                buffer.erase(0, newline + 1);
                if (line.empty()) continue;
                if (handleRuntimeResponse(line)) continue;
                std::wstring parseError;
                std::lock_guard lock(snapshotMutex_);
                if (!applyServerLine(line, &snapshot_, &parseError)) {
                    snapshot_.status = parseError;
                    ++snapshot_.sequence;
                    valid = false;
                    break;
                }
                if (snapshot_.connected) everConnected = true;
            }
        }
        const std::uintptr_t expected = static_cast<std::uintptr_t>(socket);
        std::uintptr_t current = expected;
        if (socket_.compare_exchange_strong(
                current, static_cast<std::uintptr_t>(INVALID_SOCKET)))
            closesocket(socket);
        if (running_.load())
            setStatus(everConnected
                ? L"VPX link lost; reconnecting…"
                : L"No compatible VPX Kiki session answered.");
        for (int tick = 0; running_.load() && tick < 10; ++tick) Sleep(100);
    }
    if (running_.load() && !everConnected)
        setStatus((keepWaitingForFirstAnswer
                       ? L"VPX closed before a Kiki session answered at 127.0.0.1:"
                       : L"No Kiki engine answered at 127.0.0.1:") +
                  std::to_wstring(port) + L".");
    running_ = false;
    WSACleanup();
}

}  // namespace kiki::native::remote
