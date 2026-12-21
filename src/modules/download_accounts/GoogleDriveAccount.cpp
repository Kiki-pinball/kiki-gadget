#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include "GoogleDriveAccount.h"
#ifdef KIKI_HAS_GOOGLE_CLIENT
#include "GoogleClientConfig.h"
#endif
#include "modules/updates/download/WindowsHttpRequest.h"
#include "platform/windows/PortableEnvironment.h"
#include "platform/windows/ProtectedData.h"
#include <bcrypt.h>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <mutex>

namespace kiki::native::google_drive {
bool embeddedClientConfigured() {
#ifdef KIKI_HAS_GOOGLE_CLIENT
    Client client;
    return parseClient(std::string_view(reinterpret_cast<const char *>(kGoogleClientJson),
                                      sizeof(kGoogleClientJson)), &client, nullptr);
#else
    return false;
#endif
}

namespace {
using namespace download_detail;
std::mutex accountMutex;
constexpr wchar_t kClientFile[] = L"google-drive-client.dat";
constexpr wchar_t kAccountFile[] = L"google-drive-account.dat";
constexpr wchar_t kTokenUrl[] = L"https://oauth2.googleapis.com/token";
std::int64_t nowSeconds() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}
std::string field(const json::Value &document, const char *name) {
    const auto *value = document.find(name);
    return value && value->isString() ? value->string() : std::string();
}
bool fail(std::wstring *error, const std::wstring &message) { setError(error, message); return false; }
void trace(const Log &log, const std::wstring &message) {
    if (log) log(L"[download-account] provider=GoogleDrive " + message);
}
bool readFile(const std::wstring &path, std::string *bytes) {
    std::ifstream input(std::filesystem::path(path), std::ios::binary);
    if (!input) return false;
    bytes->resize(128 * 1024 + 1);
    input.read(bytes->data(), static_cast<std::streamsize>(bytes->size()));
    bytes->resize(static_cast<std::size_t>(input.gcount()));
    return bytes->size() <= 128 * 1024 && !input.bad();
}
bool readProtected(const std::wstring &path, json::Value *document) {
    std::string bytes, plain;
    return readFile(path, &bytes) && protected_data::unprotect(bytes, &plain, nullptr) && json::parse(plain, document);
}
std::string randomString() {
    std::array<unsigned char, 32> random{};
    if (BCryptGenRandom(nullptr, random.data(), static_cast<ULONG>(random.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) return {};
    constexpr char digits[] = "0123456789abcdef";
    std::string result;
    for (auto c : random) { result += digits[c >> 4]; result += digits[c & 15]; }
    return result;
}
bool storeProtected(const std::wstring &directory, const wchar_t *name,
                    const json::Value &document, std::wstring *error) {
    if (directory.empty()) return fail(error, L"The Kiki data directory is unavailable.");
    std::string encrypted;
    if (!protected_data::protect(json::encode(document), &encrypted, error)) return false;
    std::error_code ec;
    std::filesystem::create_directories(directory, ec);
    if (ec) return fail(error, L"Cannot create the account directory: " + wide(ec.message()));
    const auto nonce = randomString();
    if (nonce.empty()) return fail(error, L"Windows could not generate account storage randomness.");
    const auto path = joinPath(directory, name);
    const auto temporary = path + L"." + wide(nonce) + L".tmp";
    HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return fail(error, L"Cannot create the saved account: " + windowsError(GetLastError()));
    DWORD written = 0;
    bool ok = WriteFile(file, encrypted.data(), static_cast<DWORD>(encrypted.size()), &written, nullptr) && written == encrypted.size();
    if (ok) ok = FlushFileBuffers(file) != FALSE;
    CloseHandle(file);
    if (ok) ok = MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
    if (!ok) {
        const auto code = GetLastError(); DeleteFileW(temporary.c_str());
        return fail(error, L"Cannot save the Google account: " + windowsError(code));
    }
    return true;
}
bool loadClient(const std::wstring &directory, Client *client) {
    json::Value document;
    const auto path = joinPath(directory, kClientFile);
    if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES)
        return readProtected(path, &document) && parseClient(json::encode(document), client, nullptr);
#ifdef KIKI_HAS_GOOGLE_CLIENT
    return parseClient(std::string_view(reinterpret_cast<const char *>(kGoogleClientJson), sizeof(kGoogleClientJson)), client, nullptr);
#else
    return false;
#endif
}
bool loadTokens(const std::wstring &directory, const Client &client,
                Tokens *tokens, std::string *name) {
    json::Value document;
    if (!readProtected(joinPath(directory, kAccountFile), &document) || field(document, "client_id") != client.id ||
        field(document, "token_kind") != "kiki-identity-v1") return false;
    const auto *expiry = document.find("expires_at");
    tokens->refresh = field(document, "refresh_token");
    tokens->identity = field(document, "id_token");
    *name = field(document, "account");
    return expiry && expiry->integer(&tokens->expiresAt) && !tokens->refresh.empty() && !tokens->identity.empty() && !name->empty();
}
bool saveTokens(const std::wstring &directory, const Client &client,
                const Tokens &tokens, const std::string &name, std::wstring *error) {
    return storeProtected(directory, kAccountFile, json::Value(json::Value::Object{
        {"client_id", json::Value(client.id)}, {"account", json::Value(name)},
        {"token_kind", json::Value(std::string("kiki-identity-v1"))},
        {"id_token", json::Value(tokens.identity)}, {"refresh_token", json::Value(tokens.refresh)},
        {"expires_at", json::Value(json::Number{std::to_string(tokens.expiresAt)})}}), error);
}
bool requestJson(const std::wstring &url, const HttpExchange &options,
                 std::wstring_view stage, json::Value *document,
                 std::wstring *error, const Log &log,
                 const std::vector<std::string> &secrets = {}, bool *notInvited = nullptr) {
    InternetHandle session, connection, request;
    HttpResponse response;
    if (!exchange(url, options, &session, &connection, &request, &response, error)) {
        trace(log, L"stage=" + std::wstring(stage) + L" transport=failure"); return false;
    }
    trace(log, L"stage=" + std::wstring(stage) + L" status=" + std::to_wstring(response.status));
    std::string body;
    if (!readBody(request.value, 4 * 1024 * 1024, &body, error)) return false;
    const bool parsed = json::parse(body, document, nullptr, 4 * 1024 * 1024);
    if (response.status != 200) {
        if (notInvited) *notInvited = parsed && invitationDenied(response.status, *document);
        *error = responseError(stage, response.status, *document, secrets);
        trace(log, *error); return false;
    }
    if (!parsed) return fail(error, L"Google returned an invalid JSON response during " + std::wstring(stage) + L".");
    return true;
}
HttpExchange bearer(const std::string &token) {
    HttpExchange options;
    options.originHeaders = {L"Authorization: Bearer " + wide(token)};
    options.acceptAnyStatus = true; options.followRedirects = false; options.manageCookiesManually = true;
    return options;
}
bool memberAccount(const std::string &token, const std::string &refresh, std::string *name,
                   std::wstring *error, const Log &log, bool *notInvited) {
    json::Value document;
    if (!requestJson(std::wstring(kGatewayUrl) + L"account", bearer(token), L"Kiki membership",
                     &document, error, log, {token, refresh}, notInvited)) return false;
    *name = field(document, "email");
    return (!name->empty() && !field(document, "subject").empty()) ||
        fail(error, L"Kiki could not confirm this account's access to the library.");
}
bool tokenRequest(const Client &client, const std::string &fields, Tokens *tokens,
                  std::wstring *error, const Log &log,
                  std::vector<std::string> secrets, bool *needsSignIn = nullptr) {
    HttpExchange options;
    options.verb = L"POST"; options.acceptAnyStatus = true; options.followRedirects = false;
    options.manageCookiesManually = true;
    options.headers = {L"Content-Type: application/x-www-form-urlencoded"};
    options.body = "client_id=" + encode(client.id) + "&client_secret=" + encode(client.secret) + fields;
    secrets.push_back(client.secret); secrets.push_back(tokens->refresh); secrets.push_back(tokens->identity);
    json::Value document;
    const bool received = requestJson(kTokenUrl, options, L"token", &document, error, log, secrets);
    if (!received && needsSignIn)
        *needsSignIn = field(document, "error") == "invalid_grant";
    return received && parseTokens(document, nowSeconds(), tokens, error);
}
struct Winsock {
    bool ready = false;
    Winsock() { WSADATA data{}; ready = WSAStartup(MAKEWORD(2,2), &data) == 0; }
    ~Winsock() { if (ready) WSACleanup(); }
};
struct Socket {
    SOCKET value = INVALID_SOCKET;
    ~Socket() { if (value != INVALID_SOCKET) closesocket(value); }
};
bool waitForCallback(SOCKET listener, std::string_view state, const Cancelled &cancelled,
                     std::string *code, std::wstring *error) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::minutes(5);
    while (std::chrono::steady_clock::now() < deadline) {
        if (cancelled && cancelled()) return fail(error, L"Google sign-in cancelled.");
        fd_set readable; FD_ZERO(&readable); FD_SET(listener, &readable);
        timeval timeout{0, 200000};
        const int selected = select(0, &readable, nullptr, nullptr, &timeout);
        if (selected == SOCKET_ERROR) return fail(error, L"The Google sign-in return listener failed.");
        if (!selected) continue;
        Socket client{accept(listener, nullptr, nullptr)};
        if (client.value == INVALID_SOCKET) continue;
        DWORD receiveTimeout = 500;
        setsockopt(client.value, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char *>(&receiveTimeout), sizeof(receiveTimeout));
        setsockopt(client.value, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char *>(&receiveTimeout), sizeof(receiveTimeout));
        std::string request;
        const auto requestDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        std::array<char, 2048> buffer{};
        while (request.size() < 16384 && request.find("\r\n") == std::string::npos &&
               std::chrono::steady_clock::now() < requestDeadline && !(cancelled && cancelled())) {
            const int count = recv(client.value, buffer.data(), static_cast<int>(buffer.size()), 0);
            if (count <= 0) break;
            request.append(buffer.data(), count);
        }
        Callback callback;
        const auto end = request.find(' ', 4);
        if (request.size() <= 16384 && request.find("\r\n") != std::string::npos &&
            request.substr(0, 4) == "GET " && end != std::string::npos)
            callback = parseCallback(std::string_view(request).substr(4, end-4), state);
        // Never reflect the request, authorization code, or Google's error into HTML.
        const std::string body = callback.matched
            ? "<!doctype html><title>Kiki Gadget</title><h1>Return to Kiki Gadget</h1><p>Gadget is finishing your Google sign-in. You can close this tab.</p>"
            : "<!doctype html><title>Kiki Gadget</title><p>This request does not match the current sign-in.</p>";
        const std::string reply = std::string("HTTP/1.1 ") + (callback.matched ? "200 OK" : "400 Bad Request") +
            "\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\nContent-Security-Policy: default-src 'none'\r\nReferrer-Policy: no-referrer\r\nConnection: close\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
        send(client.value, reply.data(), static_cast<int>(reply.size()), 0);
        if (!callback.matched) continue;
        if (!callback.error.empty()) {
            if (callback.error == "access_denied") return fail(error, L"Google sign-in was declined; no account was changed.");
            return fail(error, responseError(L"authorization", 200, json::Value(json::Value::Object{{"error", json::Value(callback.error)}})));
        }
        *code = std::move(callback.code);
        return true;
    }
    return fail(error, L"Google sign-in timed out after five minutes. Try signing in again.");
}
}
Session::Session(std::wstring directory) : directory_(std::move(directory)) {}
bool Session::configured() const {
    std::lock_guard<std::mutex> lock(accountMutex); Client client;
    return loadClient(directory_, &client);
}
bool Session::importClient(const std::wstring &path, std::wstring *error) {
    std::string bytes; Client client;
    if (!readFile(path, &bytes)) return fail(error, L"Cannot read the Google Desktop client JSON (maximum 128 KB).");
    if (!parseClient(bytes, &client, error)) return false;
    std::lock_guard<std::mutex> lock(accountMutex);
    return storeProtected(directory_, kClientFile, json::Value(json::Value::Object{
        {"installed", json::Value(json::Value::Object{{"client_id", json::Value(client.id)}, {"client_secret", json::Value(client.secret)}})}}), error);
}
Account Session::account() const {
    if (!*kGatewayUrl) return {};
    std::lock_guard<std::mutex> lock(accountMutex);
    Client client; Tokens tokens; std::string name;
    if (!loadClient(directory_, &client) || !loadTokens(directory_, client, &tokens, &name)) return {};
    return {true, wide(name)};
}
bool Session::signOut(std::wstring *error) {
    std::lock_guard<std::mutex> lock(accountMutex);
    if (DeleteFileW(joinPath(directory_, kAccountFile).c_str())) return true;
    const auto code = GetLastError();
    return code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND || fail(error, L"Cannot remove the saved Google account: " + windowsError(code));
}
bool Session::signIn(const OpenBrowser &openBrowser, const Cancelled &cancelled,
                     std::wstring *error, const Log &log, bool *notInvited) {
    if (!*kGatewayUrl) return fail(error, L"Shared Library is not configured for this build.");
    if (notInvited) *notInvited = false;
    Client client;
    { std::lock_guard<std::mutex> lock(accountMutex);
      if (!loadClient(directory_, &client)) return fail(error, L"Google sign-in needs Gadget's Desktop OAuth client. Import the client JSON in Shared Library first."); }
    trace(log, L"stage=begin");
    Winsock winsock;
    if (!winsock.ready) return fail(error, L"Windows could not start the Google sign-in return listener.");
    Socket listener{socket(AF_INET, SOCK_STREAM, IPPROTO_TCP)};
    BOOL exclusive = TRUE;
    if (listener.value == INVALID_SOCKET || setsockopt(listener.value, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char *>(&exclusive), sizeof(exclusive)))
        return fail(error, L"Windows could not reserve the Google sign-in return socket.");
    sockaddr_in address{}; address.sin_family = AF_INET; address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(listener.value, reinterpret_cast<const sockaddr *>(&address), sizeof(address)) || listen(listener.value, 4))
        return fail(error, L"Windows could not listen for Google's browser return.");
    int length = sizeof(address);
    if (getsockname(listener.value, reinterpret_cast<sockaddr *>(&address), &length)) return fail(error, L"Windows could not read the Google sign-in return port.");
    const auto state = randomString(), verifier = randomString();
    if (state.empty() || verifier.empty()) return fail(error, L"Windows could not generate secure sign-in randomness.");
    const std::string redirect = "http://127.0.0.1:" + std::to_string(ntohs(address.sin_port)) + "/";
    const auto url = authorizationUrl(client, redirect, state, verifier);
    if (url.empty() || !openBrowser || !openBrowser(wide(url))) return fail(error, L"Windows could not open Google's sign-in page.");
    trace(log, L"stage=browser-opened return=loopback pkce=S256");
    std::string code;
    if (!waitForCallback(listener.value, state, cancelled, &code, error)) { trace(log, L"result=not-authorized"); return false; }
    if (cancelled && cancelled()) return fail(error, L"Google sign-in cancelled.");
    trace(log, L"stage=callback state=valid");
    Tokens tokens;
    if (!tokenRequest(client, "&grant_type=authorization_code&code=" + encode(code) + "&redirect_uri=" + encode(redirect) + "&code_verifier=" + encode(verifier),
                      &tokens, error, log, {code, verifier})) return false;
    std::string name;
    if (!memberAccount(tokens.identity, tokens.refresh, &name, error, log, notInvited)) return false;
    if (cancelled && cancelled()) return fail(error, L"Google sign-in cancelled; no account was saved.");
    std::lock_guard<std::mutex> lock(accountMutex);
    if (!saveTokens(directory_, client, tokens, name, error)) return false;
    trace(log, L"result=success session=encrypted");
    return true;
}
bool Session::identityToken(std::string *token, std::wstring *error, const Log &log, bool *needsSignIn) {
    if (!*kGatewayUrl) return fail(error, L"Shared Library is not configured for this build.");
    if (needsSignIn) *needsSignIn = false;
    Client client; Tokens tokens; std::string name;
    {
        std::lock_guard<std::mutex> lock(accountMutex);
        if (!loadClient(directory_, &client) || !loadTokens(directory_, client, &tokens, &name)) {
            if (needsSignIn) *needsSignIn = true;
            return fail(error, L"Sign in to Kiki with Google in Options > Shared Library, then retry.");
        }
    }
    if (tokens.expiresAt <= nowSeconds() + 60) {
        trace(log, L"stage=refresh");
        const auto originalRefresh = tokens.refresh;
        if (!tokenRequest(client, "&grant_type=refresh_token&refresh_token=" + encode(tokens.refresh), &tokens, error, log, {}, needsSignIn)) return false;
        // Network requests run without the storage lock. Recheck before writing so
        // removal or an account change during renewal cannot recreate stale state.
        std::lock_guard<std::mutex> lock(accountMutex);
        Client currentClient; Tokens currentTokens; std::string currentName;
        if (!loadClient(directory_, &currentClient) || currentClient.id != client.id ||
            !loadTokens(directory_, client, &currentTokens, &currentName) || currentTokens.refresh != originalRefresh)
            return fail(error, L"The saved Google account changed during token renewal. Retry the operation.");
        if (!saveTokens(directory_, client, tokens, name, error)) return false;
    }
    *token = tokens.identity;
    return true;
}
bool Session::checkMembership(std::wstring *error, bool *needsSignIn, const Log &log, bool *notInvited) {
    if (notInvited) *notInvited = false;
    std::string token, name;
    return identityToken(&token, error, log, needsSignIn) && memberAccount(token, {}, &name, error, log, notInvited);
}
bool Session::getJson(const std::wstring &url, json::Value *document, std::wstring *error, const Log &log) {
    if (!*kGatewayUrl || url.rfind(kGatewayUrl, 0) != 0) return fail(error, L"Refusing to send the Kiki sign-in token outside the Kiki file service.");
    std::string token;
    if (!identityToken(&token, error, log)) return false;
    return requestJson(url, bearer(token), L"Kiki file service", document, error, log, {token});
}
}  // namespace kiki::native::google_drive
