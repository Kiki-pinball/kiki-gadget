#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "GoogleDriveAccount.h"
#ifdef _WIN32
#include "platform/windows/PortableEnvironment.h"
#include <bcrypt.h>
#else
#include "platform/ImportFile.h"
#include <openssl/evp.h>
#endif
#include <algorithm>
#include <array>
#include <cctype>
#include <map>

namespace kiki::native::google_drive {
namespace {
std::string field(const json::Value &value, const char *name) {
    const auto *item = value.find(name);
    return item && item->isString() ? item->string() : std::string();
}
bool fail(std::wstring *error, const wchar_t *message) {
    if (error) *error = message;
    return false;
}
int hex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
bool decode(std::string_view input, std::string *out) {
    out->clear();
    for (std::size_t i = 0; i < input.size(); ++i) {
        char c = input[i];
        if (c == '%') {
            if (i + 2 >= input.size() || hex(input[i+1]) < 0 || hex(input[i+2]) < 0) return false;
            c = static_cast<char>((hex(input[i+1]) << 4) | hex(input[i+2]));
            i += 2;
        } else if (c == '+') c = ' ';
        if (static_cast<unsigned char>(c) < 32 || c == 127) return false;
        out->push_back(c);
    }
    return true;
}
bool safeToken(const std::string &token) {
    return !token.empty() && token.size() <= 16384 &&
        std::all_of(token.begin(), token.end(), [](unsigned char c) { return c > 32 && c < 127; });
}
}
std::string encode(std::string_view value) {
    static const char hexDigits[] = "0123456789ABCDEF";
    std::string result;
    for (unsigned char c : value) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') result += c;
        else { result += '%'; result += hexDigits[c >> 4]; result += hexDigits[c & 15]; }
    }
    return result;
}
std::string pkceChallenge(std::string_view verifier) {
#ifdef _WIN32
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    std::array<unsigned char, 32> digest{};
    NTSTATUS status = BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0);
    if (status >= 0) status = BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0);
    if (status >= 0) status = BCryptHashData(hash, reinterpret_cast<PUCHAR>(const_cast<char *>(verifier.data())), static_cast<ULONG>(verifier.size()), 0);
    if (status >= 0) status = BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0);
    if (hash) BCryptDestroyHash(hash);
    if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
    if (status < 0) return {};
#else
    std::array<unsigned char, 32> digest{};
    unsigned length = 0;
    if (!EVP_Digest(verifier.data(), verifier.size(), digest.data(), &length, EVP_sha256(), nullptr) ||
        length != digest.size()) return {};
#endif
    static constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string result;
    unsigned accumulator = 0; int bits = 0;
    for (unsigned char c : digest) {
        accumulator = (accumulator << 8) | c; bits += 8;
        while (bits >= 6) { bits -= 6; result += alphabet[(accumulator >> bits) & 63]; }
    }
    if (bits) result += alphabet[(accumulator << (6 - bits)) & 63];
    return result;
}
std::string authorizationUrl(const Client &client, std::string_view redirect,
                             std::string_view state, std::string_view verifier) {
    const auto challenge = pkceChallenge(verifier);
    if (challenge.empty()) return {};
    return "https://accounts.google.com/o/oauth2/v2/auth?client_id=" + encode(client.id) +
        "&redirect_uri=" + encode(redirect) + "&response_type=code&scope=" + encode(kScope) +
        "&access_type=offline&include_granted_scopes=false&prompt=consent%20select_account&state=" + encode(state) +
        "&code_challenge_method=S256&code_challenge=" + challenge;
}
Callback parseCallback(std::string_view target, std::string_view state) {
    Callback result;
    if (target.size() > 16384 || target.substr(0, 2) != "/?" || target.find('#') != std::string_view::npos) return result;
    target.remove_prefix(2);
    std::map<std::string, std::string> fields;
    while (!target.empty()) {
        const auto end = target.find('&');
        const auto part = target.substr(0, end);
        const auto equal = part.find('=');
        std::string name, value;
        if (equal == std::string_view::npos || !decode(part.substr(0, equal), &name) ||
            !decode(part.substr(equal + 1), &value) || !fields.emplace(name, value).second) return result;
        if (end == std::string_view::npos) break;
        target.remove_prefix(end + 1);
    }
    const auto found = fields.find("state");
    if (state.empty() || found == fields.end() || found->second.size() != state.size()) return result;
    unsigned difference = 0;
    for (std::size_t i = 0; i < state.size(); ++i) difference |= static_cast<unsigned char>(found->second[i] ^ state[i]);
    if (difference) return result;
    result.code = fields["code"]; result.error = fields["error"];
    result.matched = (!result.code.empty()) != (!result.error.empty());
    return result;
}
bool parseClient(std::string_view bytes, Client *client, std::wstring *error) {
    json::Value document;
    if (!json::parse(bytes, &document, nullptr, 65536)) return fail(error, L"The Google client file is not valid JSON.");
    const auto *installed = document.find("installed");
    if (!installed || !installed->isObject()) return fail(error, L"Choose a Google OAuth client JSON for a Desktop app, not a Web application.");
    Client result{field(*installed, "client_id"), field(*installed, "client_secret")};
    constexpr std::string_view suffix = ".apps.googleusercontent.com";
    if (result.id.size() <= suffix.size() || result.id.size() > 256 ||
        result.id.compare(result.id.size()-suffix.size(), suffix.size(), suffix) != 0 ||
        !std::all_of(result.id.begin(), result.id.end(), [](unsigned char c) { return std::isalnum(c) || c == '-' || c == '.'; }) ||
        !safeToken(result.secret)) return fail(error, L"The Google Desktop client file is missing a valid client ID or client secret.");
    *client = std::move(result);
    return true;
}
bool parseTokens(const json::Value &document, std::int64_t now,
                  Tokens *tokens, std::wstring *error) {
    Tokens result = *tokens;
    result.identity = field(document, "id_token");
    const auto refresh = field(document, "refresh_token");
    if (!refresh.empty()) result.refresh = refresh;
    const auto *expires = document.find("expires_in");
    std::int64_t seconds = 0;
    const auto scope = field(document, "scope");
    bool openid = scope.empty(), email = scope.empty(); // Refresh may omit unchanged scopes.
    std::size_t start = 0;
    while (start < scope.size()) {
        const auto end = scope.find(' ', start);
        const auto item = scope.substr(start, end == std::string::npos ? end : end-start);
        if (item == "openid") openid = true;
        else if (item == "email" || item == "https://www.googleapis.com/auth/userinfo.email") email = true;
        else return fail(error, L"Google returned permissions beyond Kiki sign-in. Remove the old Kiki connection in your Google account, then sign in again.");
        if (end == std::string::npos) break;
        start = end + 1;
    }
    if (!openid || !email) return fail(error, L"Google did not provide the identity permissions needed to sign in to Kiki.");
    if (!safeToken(result.identity) || !safeToken(result.refresh) || field(document, "token_type") != "Bearer" ||
        !expires || !expires->integer(&seconds) || seconds <= 0 || seconds > 86400)
        return fail(error, L"Google returned an incomplete token response; no account was saved.");
    result.expiresAt = now + seconds;
    *tokens = std::move(result);
    return true;
}
bool invitationDenied(unsigned status, const json::Value &document) {
    const auto *failure = document.find("error");
    return status == 403 && failure && failure->isObject() &&
           field(*failure, "status") == "NOT_A_MEMBER";
}

std::wstring responseError(std::wstring_view stage, unsigned status,
                           const json::Value &document, const std::vector<std::string> &secrets) {
    const auto *failure = document.find("error");
    std::string code = failure && failure->isString() ? failure->string() : field(document, "status");
    std::string message = field(document, "error_description");
    if (failure && failure->isObject()) {
        code = field(*failure, "status"); message = field(*failure, "message");
    }
    if (stage == L"Kiki membership" && invitationDenied(status, document))
        return L"This Google account doesn't have access to the Kiki library. Try the account that received the invitation.";
    std::string detail = code + (message.empty() ? "" : ": " + message);
    for (const auto &secret : secrets) {
        if (secret.empty()) continue;
        for (const auto &value : {secret, encode(secret)}) {
            std::size_t at = 0;
            while ((at = detail.find(value, at)) != std::string::npos) { detail.replace(at, value.size(), "[redacted]"); at += 10; }
        }
    }
    for (char &c : detail) if (static_cast<unsigned char>(c) < 32 || c == 127) c = ' ';
    if (detail.size() > 800) detail.resize(800);
    std::wstring result = L"Google " + std::wstring(stage) + L" failed (HTTP " + std::to_wstring(status) + L")";
    if (!detail.empty()) result += L": " + wide(detail);
    else result += L". The response contained no structured Google error.";
    if (code == "invalid_grant") result += L" Sign in again; Google no longer accepts the saved authorization.";
    return result;
}
}  // namespace kiki::native::google_drive
