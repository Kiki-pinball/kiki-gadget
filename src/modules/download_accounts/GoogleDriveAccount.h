#pragma once
#include "core/Json.h"
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace kiki::native::google_drive {
using Log = std::function<void(const std::wstring &)>;
using Cancelled = std::function<bool()>;
using OpenBrowser = std::function<bool(const std::wstring &)>;
inline constexpr char kScope[] = "openid email";
#ifdef KIKI_LIBRARY_URL
inline constexpr wchar_t kGatewayUrl[] = KIKI_LIBRARY_URL;
#else
inline constexpr wchar_t kGatewayUrl[] = L"";
#endif
inline std::wstring romSetDownloadUrl(const std::wstring &id) {
    return std::wstring(kGatewayUrl) + L"romsets/" + id + L"/content";
}
struct Client { std::string id, secret; };
struct Tokens {
    std::string identity, refresh;
    std::int64_t expiresAt = 0;
};
struct Account { bool signedIn = false; std::wstring name; };
struct Callback { bool matched = false; std::string code, error; };
std::string encode(std::string_view value);
std::string pkceChallenge(std::string_view verifier);
std::string authorizationUrl(const Client &client, std::string_view redirect,
                             std::string_view state, std::string_view verifier);
Callback parseCallback(std::string_view target, std::string_view state);
bool parseClient(std::string_view bytes, Client *client, std::wstring *error);
// Checks only the executable's registration, never a locally imported client.
bool embeddedClientConfigured();
bool parseTokens(const json::Value &document, std::int64_t now,
                  Tokens *tokens, std::wstring *error);
bool invitationDenied(unsigned status, const json::Value &document);
std::wstring responseError(std::wstring_view stage, unsigned status,
                           const json::Value &document,
                           const std::vector<std::string> &secrets = {});

// Google endpoints are fixed in code; imported client JSON supplies identifiers only.
class Session {
public:
    explicit Session(std::wstring directory);
    bool configured() const;
    bool importClient(const std::wstring &path, std::wstring *error);
    Account account() const;
    bool signIn(const OpenBrowser &openBrowser, const Cancelled &cancelled,
                std::wstring *error, const Log &log = {}, bool *notInvited = nullptr);
    bool signOut(std::wstring *error);
    bool identityToken(std::string *token, std::wstring *error, const Log &log = {},
                     bool *needsSignIn = nullptr);
    bool checkMembership(std::wstring *error, bool *needsSignIn, const Log &log = {},
                         bool *notInvited = nullptr);
    bool getJson(const std::wstring &url, json::Value *document,
                 std::wstring *error, const Log &log = {});
private:
    std::wstring directory_;
};
}  // namespace kiki::native::google_drive
