#pragma once

#include "ForumDownloadPage.h"
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

/* A signed-in VPUniverse (Invision Community) session that can fetch file
 * downloads the site hides from anonymous visitors. The cookie jar is kept
 * in the central data root as vpuniverse-session.json, protected with DPAPI
 * for the current Windows user.
 *
 * A live sign-in on 2026-09-09 returned HTTP 301 with signed-in cookies
 * after adding _processLogin=usernamepassword. Download confirmation pages
 * are a separate site flow; a saved session does not prove file delivery. */
namespace kiki::native::forum {

inline constexpr wchar_t kLoginUrl[] = L"https://vpuniverse.com/login/";
inline constexpr wchar_t kSessionFileName[] = L"vpuniverse-session.json";

using SignInLog = std::function<void(const std::wstring &)>;

using CookieJar = std::map<std::wstring, std::wstring>;
using DownloadProgress = std::function<bool(std::uint64_t downloadedBytes,
                                            std::uint64_t totalBytes)>;

/* Pure pieces of the exchange, exposed for tests. */
std::string extractCsrfKey(std::string_view loginPageHtml);
/* Only error elements are extracted; form fields and scripts are
 * excluded. Known credentials/session values are redacted before display. */
std::wstring extractSignInError(std::string_view html,
                                const std::vector<std::string> &secrets);
std::wstring signInFailure(std::wstring_view stage, unsigned status,
                           bool challenged, const std::wstring &siteError,
                           bool returnedLoginForm);
std::string formEncode(
    const std::vector<std::pair<std::string, std::string>> &fields);
std::string signInFormBody(const std::wstring &nameOrEmail,
                            const std::wstring &password,
                            const std::string &csrfKey);
/* Folds Set-Cookie lines into the jar; a cookie set to an empty value or
 * "deleted" leaves the jar. */
void absorbSetCookies(const std::vector<std::wstring> &setCookies,
                      CookieJar *jar);
std::wstring cookieHeader(const CookieJar &jar);
bool jarMarksSignedIn(const CookieJar &jar);
/* "<page>?do=download", or "&do=download" when the page already carries a
 * query. */
std::wstring downloadUrlFor(std::wstring_view pageUrl);
/* The filename from a Content-Disposition header, or empty. */
std::wstring attachmentFileName(std::wstring_view contentDisposition);

/* DPAPI wrappers (user scope) with base64 text, exposed for the round-trip
 * test. */
bool protectForCurrentUser(const std::string &plain, std::string *base64,
                           std::wstring *error);
bool unprotectForCurrentUser(const std::string &base64, std::string *plain,
                             std::wstring *error);

class Session {
public:
    /* stateDirectory is where the session file lives; the central data
     * root in the application. */
    explicit Session(std::wstring stateDirectory, Provider provider = Provider::VPUniverse);
    Provider provider() const { return provider_; }

    /* Reads the stored session. A missing or unreadable file simply leaves
     * the session signed out. */
    void load();
    bool signedIn() const;
    const std::wstring &accountName() const { return accountName_; }

    /* Performs the whole sign-in exchange on the calling thread. */
    bool signIn(const std::wstring &nameOrEmail, const std::wstring &password,
                std::wstring *error, const SignInLog &log = {});
    bool signOut(std::wstring *error = nullptr);

    /* Touches the site's front page with the saved cookies so the session
     * stays current, re-saving whatever cookies the site rotates. A page
     * the site renders for a guest means the sign-in is no longer
     * honoured: the saved session is removed and `error` says to sign in
     * again. A transport or edge failure keeps the session and reports
     * it. Returns true while the session is still good. */
    bool refresh(std::wstring *error, const SignInLog &log = {});

    /* Follows the site's download pages until a file or an asset choice.
     * A choice returns false with an empty error and populated choices.
     * Resume with the exact URL selected by the user. */
    bool downloadFile(const std::wstring &pageUrl,
                      const std::wstring &destinationPath,
                      std::wstring *serverFileName,
                      const DownloadProgress &progress, std::wstring *error,
                      forum::DownloadPage *choice = nullptr,
                      const SignInLog &log = {},
                      forum::DownloadFlow *flow = nullptr);

    std::wstring sessionFilePath() const;

private:
    bool store(std::wstring *error) const;
    bool signInVpForums(const std::wstring &name, const std::wstring &password,
                        std::wstring *error, const SignInLog &log);

    Provider provider_ = Provider::VPUniverse;
    std::wstring stateDirectory_;
    std::wstring accountName_;
    CookieJar jar_;
};

}  // namespace kiki::native::forum
