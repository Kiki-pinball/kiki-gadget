#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "ForumSession.h"
#include "platform/windows/WebDownloadUrl.h"

#include "core/Json.h"
#include "platform/windows/ProtectedData.h"
#include "modules/updates/download/WindowsHttpRequest.h"
#include "platform/windows/PortableEnvironment.h"

#include <windows.h>
#include <wincrypt.h>

#include <algorithm>
#include <array>
#include <set>
#include <cctype>
#include <cstdlib>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace fs = std::filesystem;

namespace kiki::native::forum {
namespace {

constexpr std::uint64_t kMaximumPageBytes = 4ULL * 1024 * 1024;

void setError(std::wstring *error, const std::wstring &message) {
    if (error) *error = message;
}

std::wstring_view trimWide(std::wstring_view text) {
    while (!text.empty() && std::iswspace(text.front())) text.remove_prefix(1);
    while (!text.empty() && std::iswspace(text.back())) text.remove_suffix(1);
    return text;
}

bool startsWithIgnoringCase(std::wstring_view text, std::wstring_view prefix) {
    if (text.size() < prefix.size()) return false;
    for (std::size_t index = 0; index < prefix.size(); ++index)
        if (std::towlower(text[index]) != std::towlower(prefix[index]))
            return false;
    return true;
}

std::string base64Encode(const std::uint8_t *bytes, std::size_t count) {
    static constexpr char kAlphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string text;
    text.reserve((count + 2) / 3 * 4);
    for (std::size_t index = 0; index < count; index += 3) {
        const std::uint32_t chunk =
            (static_cast<std::uint32_t>(bytes[index]) << 16) |
            (index + 1 < count ? static_cast<std::uint32_t>(bytes[index + 1]) << 8 : 0) |
            (index + 2 < count ? static_cast<std::uint32_t>(bytes[index + 2]) : 0);
        text.push_back(kAlphabet[(chunk >> 18) & 63]);
        text.push_back(kAlphabet[(chunk >> 12) & 63]);
        text.push_back(index + 1 < count ? kAlphabet[(chunk >> 6) & 63] : '=');
        text.push_back(index + 2 < count ? kAlphabet[chunk & 63] : '=');
    }
    return text;
}

/* The attribute value after `name="` inside one HTML tag, or empty. */
std::string attributeValue(std::string_view tag, std::string_view name) {
    std::size_t position = 0;
    while ((position = tag.find(name, position)) != std::string_view::npos) {
        const std::size_t equals = position + name.size();
        if (position > 0 && !std::isspace(static_cast<unsigned char>(tag[position - 1]))) {
            position = equals;
            continue;
        }
        std::size_t cursor = equals;
        while (cursor < tag.size() && std::isspace(static_cast<unsigned char>(tag[cursor]))) ++cursor;
        if (cursor >= tag.size() || tag[cursor] != '=') {
            position = equals;
            continue;
        }
        ++cursor;
        while (cursor < tag.size() && std::isspace(static_cast<unsigned char>(tag[cursor]))) ++cursor;
        if (cursor >= tag.size()) return {};
        const char quote = tag[cursor];
        if (quote == '"' || quote == '\'') {
            const std::size_t end = tag.find(quote, cursor + 1);
            if (end == std::string_view::npos) return {};
            return std::string(tag.substr(cursor + 1, end - cursor - 1));
        }
        std::size_t end = cursor;
        while (end < tag.size() && !std::isspace(static_cast<unsigned char>(tag[end])) && tag[end] != '>') ++end;
        return std::string(tag.substr(cursor, end - cursor));
    }
    return {};
}

bool writeTextFile(const std::wstring &path, const std::string &bytes,
                   std::wstring *error) {
    const std::wstring temporary = path + L".kiki-write.tmp";
    {
        std::ofstream output(fs::path(temporary), std::ios::binary | std::ios::trunc);
        if (!output || !output.write(bytes.data(), static_cast<std::streamsize>(bytes.size())) ||
            !output.flush()) {
            DeleteFileW(temporary.c_str());
            setError(error, L"Cannot write the VPUniverse session file.");
            return false;
        }
    }
    if (!MoveFileExW(temporary.c_str(), path.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        const DWORD code = GetLastError();
        DeleteFileW(temporary.c_str());
        setError(error, L"Cannot store the VPUniverse session: " + windowsError(code));
        return false;
    }
    return true;
}

/* The value of one query parameter ("confirm_download" for "do"), or "-"
 * when absent, for log lines that name a download step without repeating
 * the URL's per-member keys. */
std::wstring queryValue(std::wstring_view url, std::wstring_view name) {
    std::size_t start = url.find(L'?');
    if (start == std::wstring_view::npos) return L"-";
    const std::size_t stop = url.find(L'#', start);
    const std::wstring_view query = url.substr(start + 1, stop == std::wstring_view::npos ? stop : stop - start - 1);
    std::size_t position = 0;
    while (position <= query.size()) {
        std::size_t next = query.find(L'&', position);
        if (next == std::wstring_view::npos) next = query.size();
        const std::wstring_view pair = query.substr(position, next - position);
        const std::size_t equals = pair.find(L'=');
        if (equals != std::wstring_view::npos && pair.substr(0, equals) == name) {
            const std::wstring_view value = pair.substr(equals + 1);
            return value.empty() ? std::wstring(L"-") : std::wstring(value);
        }
        position = next + 1;
    }
    return L"-";
}

std::wstring lastPathSegment(std::wstring_view url) {
    const std::size_t query = url.find_first_of(L"?#");
    if (query != std::wstring_view::npos) url = url.substr(0, query);
    while (!url.empty() && url.back() == L'/') url.remove_suffix(1);
    const std::size_t slash = url.rfind(L'/');
    return std::wstring(slash == std::wstring_view::npos ? url : url.substr(slash + 1));
}

std::wstring percentDecode(std::wstring_view text) {
    std::string bytes;
    for (std::size_t index = 0; index < text.size(); ++index) {
        if (text[index] == L'%' && index + 2 < text.size() &&
            std::iswxdigit(text[index + 1]) && std::iswxdigit(text[index + 2])) {
            const wchar_t hex[3] = {text[index + 1], text[index + 2], 0};
            bytes.push_back(static_cast<char>(wcstol(hex, nullptr, 16)));
            index += 2;
        } else if (text[index] < 0x80) {
            bytes.push_back(static_cast<char>(text[index]));
        } else {
            bytes += utf8(std::wstring(1, text[index]));
        }
    }
    return wide(bytes);
}

std::wstring safeFileName(std::wstring name) {
    for (wchar_t &character : name)
        if (character == L'/' || character == L'\\' || character == L':' ||
            character == L'"' || character == L'<' || character == L'>' ||
            character == L'|' || character == L'*' || character == L'?')
            character = L'_';
    return name;
}

}  // namespace

std::string extractCsrfKey(std::string_view html) {
    /* UNVERIFIED: Invision Community renders the key as a hidden input,
     * <input type="hidden" name="csrfKey" value="...">, and also as
     * ips.setSetting('csrfKey', "..."). The input is tried first; the
     * setting is the fallback should the login page ever lose the input. */
    std::size_t position = 0;
    while ((position = html.find("csrfKey", position)) != std::string_view::npos) {
        const std::size_t open = html.rfind('<', position);
        const std::size_t close = html.find('>', position);
        if (open != std::string_view::npos && close != std::string_view::npos &&
            close - open < 2048) {
            const std::string_view tag = html.substr(open, close - open + 1);
            if (tag.rfind("<input", 0) == 0 && attributeValue(tag, "name") == "csrfKey") {
                const std::string value = attributeValue(tag, "value");
                if (!value.empty()) return value;
            }
        }
        position += 7;
    }
    constexpr std::string_view setting = "setSetting('csrfKey'";
    const std::size_t call = html.find(setting);
    if (call != std::string_view::npos) {
        const std::size_t quote = html.find_first_of("\"'", call + setting.size());
        if (quote != std::string_view::npos) {
            const std::size_t end = html.find(html[quote], quote + 1);
            if (end != std::string_view::npos && end - quote < 256)
                return std::string(html.substr(quote + 1, end - quote - 1));
        }
    }
    return {};
}

std::wstring cloudflareBlock(std::string_view html) {
    std::string lower(html.substr(0, std::min<std::size_t>(html.size(), 64 * 1024)));
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const bool block = lower.find("<title>attention required! | cloudflare") != std::string::npos ||
        (lower.find("cloudflare") != std::string::npos &&
         lower.find("you have been blocked") != std::string::npos);
    if (!block) return {};
    std::wstring ray;
    const auto label = lower.find("ray id");
    if (label != std::string::npos) {
        for (std::size_t at = label; at < lower.size() && at < label + 400 && ray.empty(); ++at) {
            std::size_t end = at;
            while (end < lower.size() && std::isxdigit(static_cast<unsigned char>(lower[end]))) ++end;
            if (end - at >= 12) ray = wide(lower.substr(at, end - at));
            else if (end > at) at = end;
        }
    }
    return L"Cloudflare blocked this request before it reached the site" +
           (ray.empty() ? std::wstring() : L" (Ray ID " + ray + L")") +
           L". The site's protection is refusing Gadget's connection for this step, not your credentials.";
}

std::wstring extractSignInError(std::string_view html,
                                const std::vector<std::string> &secrets) {
    /* A Cloudflare block page carries no site message; naming it stops the
     * refusal from reading as a bad password or a missing permission. */
    if (const std::wstring blocked = cloudflareBlock(html); !blocked.empty()) return blocked;
    std::string lower(html);
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::string text;
    std::size_t position = 0;
    // Reads the element whose opening tag `position` sits just past into
    // `out`. Tracks nested tags of the same name so links/formatting do not
    // truncate the site's explanation or include the following form.
    const auto readElement = [&](const std::string &name, std::string *out) {
        unsigned depth = 1;
        while (position < html.size() && depth) {
            if (html[position] != '<') {
                out->push_back(html[position++]);
                continue;
            }
            const auto close = lower.find('>', position);
            if (close == std::string::npos) break;
            const std::string_view child(lower.data() + position, close - position + 1);
            const auto childEnd = child.find_first_of(" \t\r\n>/", 1);
            const std::string childName(child.substr(1, childEnd - 1));
            if (childName == "script" || childName == "style" || childName == "textarea") {
                const auto stop = lower.find("</" + childName, close + 1);
                position = stop == std::string::npos ? html.size() : stop;
                continue;
            }
            if (child.substr(0, name.size() + 2) == "</" + name &&
                (child.size() == name.size() + 3 ||
                 std::isspace(static_cast<unsigned char>(child[name.size() + 2]))))
                --depth;
            else if (childName == name && child[child.size() - 2] != '/')
                ++depth;
            out->push_back(' ');
            position = close + 1;
        }
        out->push_back(' ');
    };
    const auto hasToken = [](const std::string &tokens, const char *token) {
        return tokens.find(token) != std::string::npos;
    };
    // Invision Power Board 3 (VPForums) explains a refusal across three
    // elements: the headline h1, an error-code span, then the reason in the
    // first section-title paragraph. They are joined into one line; the
    // code span is the anchor, since section titles also head ordinary pages.
    std::string pageTitle, errorCode;
    while ((position = lower.find('<', position)) != std::string::npos) {
        const auto end = lower.find('>', position);
        if (end == std::string::npos) break;
        const std::string_view tag(lower.data() + position, end - position + 1);
        const auto nameEnd = tag.find_first_of(" \t\r\n>", 1);
        const std::string name(tag.substr(1, nameEnd - 1));
        std::string classes = attributeValue(tag, "class");
        for (char &c : classes)
            if (std::isspace(static_cast<unsigned char>(c))) c = ' ';
        const std::string tokens = " " + classes + " ";
        position = end + 1;
        // noscript carries a "JavaScript is disabled" notice styled as an error.
        if (name == "script" || name == "style" || name == "noscript") {
            const auto stop = lower.find("</" + name, position);
            position = stop == std::string::npos ? html.size() : stop;
            continue;
        }
        if (tag.substr(0, 4) == "<!--") {
            const auto stop = lower.find("-->", position - 1);
            position = stop == std::string::npos ? html.size() : stop + 3;
            continue;
        }
        if (name == "h1" && hasToken(tokens, " ipstype_pagetitle ")) {
            pageTitle.clear();
            readElement(name, &pageTitle);
            continue;
        }
        if (name == "span" && hasToken(tokens, " ipstype_smaller ")) {
            std::string code;
            readElement(name, &code);
            const auto open = code.find("[#");
            const auto shut = open == std::string::npos ? open : code.find(']', open);
            errorCode = shut == std::string::npos ? std::string() : code.substr(open, shut - open + 1);
            continue;
        }
        if (name == "p" && hasToken(tokens, " ipstype_sectiontitle ") && !errorCode.empty()) {
            text += pageTitle + " ";
            readElement(name, &text);
            text += errorCode + " ";
            errorCode.clear();
            continue;
        }
        if ((name != "div" && name != "span" && name != "p" && name != "li") ||
            (!hasToken(tokens, " ipsmessage_error ") && !hasToken(tokens, " ipsform_error ") &&
             !(hasToken(tokens, " message ") && hasToken(tokens, " error "))))
            continue;
        readElement(name, &text);
    }
    // Decode entities before redaction: a server can HTML-escape reflected
    // input. Do not retain markup, attributes, URLs or a raw response dump.
    std::string decoded;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '&') {
            const auto end = text.find(';', i + 1);
            if (end != std::string::npos && end - i < 16) {
                const auto entity = text.substr(i + 1, end - i - 1);
                unsigned code = 0;
                if (entity == "amp") code = '&';
                else if (entity == "lt") code = '<';
                else if (entity == "gt") code = '>';
                else if (entity == "quot") code = '"';
                else if (entity == "apos" || entity == "#39") code = 39;
                else if (entity == "nbsp") code = ' ';
                else if (entity.size() > 1 && entity[0] == '#') {
                    char *tail = nullptr;
                    const bool hex = entity.size() > 2 && (entity[1] == 'x' || entity[1] == 'X');
                    const auto value = strtoul(entity.c_str() + (hex ? 2 : 1), &tail, hex ? 16 : 10);
                    if (tail && !*tail && value <= 0x10ffff &&
                        !(value >= 0xd800 && value <= 0xdfff)) code = static_cast<unsigned>(value);
                }
                if (code) {
                    std::wstring chars;
                    if (code > 0xffff) {
                        code -= 0x10000;
                        chars.push_back(static_cast<wchar_t>(0xd800 + (code >> 10)));
                        chars.push_back(static_cast<wchar_t>(0xdc00 + (code & 1023)));
                    } else chars.push_back(static_cast<wchar_t>(code));
                    decoded += utf8(chars);
                    i = end;
                    continue;
                }
            }
        }
        decoded.push_back(text[i]);
    }
    decoded = utf8(percentDecode(wide(decoded)));
    auto redact = [&](const std::string &value) {
        // One- or two-character values (a member id of "1", a flag cookie)
        // would blank every matching digit in the site's own error codes.
        if (value.size() < 3) return;
        // HTML formatting may split a reflected value across tags. Match
        // without whitespace, but replace the full span in the original.
        std::string needle;
        for (unsigned char c : value)
            if (!std::isspace(c)) needle.push_back(static_cast<char>(c));
        if (needle.empty()) return;
        std::string compact;
        std::vector<std::size_t> offsets;
        for (std::size_t i = 0; i < decoded.size(); ++i) {
            if (std::isspace(static_cast<unsigned char>(decoded[i]))) continue;
            compact.push_back(decoded[i]);
            offsets.push_back(i);
        }
        std::vector<std::pair<std::size_t, std::size_t>> matches;
        std::size_t at = 0;
        while ((at = compact.find(needle, at)) != std::string::npos) {
            matches.emplace_back(offsets[at], offsets[at + needle.size() - 1] + 1);
            at += needle.size();
        }
        for (auto match = matches.rbegin(); match != matches.rend(); ++match)
            decoded.replace(match->first, match->second - match->first, "[redacted]");
    };
    auto orderedSecrets = secrets;
    std::sort(orderedSecrets.begin(), orderedSecrets.end(),
              [](const auto &left, const auto &right) { return left.size() > right.size(); });
    for (const auto &secret : orderedSecrets) {
        redact(secret);
        redact(utf8(percentDecode(wide(secret))));
        const auto encoded = formEncode({{"", secret}});
        redact(encoded.substr(1));
    }
    std::wstring result;
    for (wchar_t c : wide(decoded)) {
        if (std::iswspace(c) || c < 32 || c == 127) {
            if (!result.empty() && result.back() != L' ') result.push_back(L' ');
        } else result.push_back(c);
    }
    if (!result.empty() && result.back() == L' ') result.pop_back();
    if (result.size() > 1000) result = result.substr(0, 1000) + L"...";
    return result;
}

std::wstring signInFailure(std::wstring_view stage, unsigned status,
                           bool challenged, const std::wstring &siteError,
                           bool returnedLoginForm) {
    const std::wstring prefix = L"VPUniverse " + std::wstring(stage) +
        L" (HTTP " + std::to_wstring(status) + L"): ";
    if (challenged)
        return prefix + L"Cloudflare requires browser verification; this response does not establish whether the password is correct.";
    if (!siteError.empty()) return prefix + siteError;
    if (status == 429) return prefix + L"The site is limiting requests. Try again later.";
    if (status >= 500) return prefix + L"The site returned a server error without a sign-in explanation.";
    if (status == 401 || status == 403)
        return prefix + L"The request was refused without a sign-in explanation; the password was not confirmed invalid.";
    if (status >= 300 && status < 400)
        return prefix + L"The site redirected without establishing a signed-in session.";
    if (returnedLoginForm)
        return prefix + L"The site returned the sign-in form without an error message or a signed-in session.";
    return prefix + L"The response did not establish a signed-in session and contained no recognized sign-in error.";
}

std::string formEncode(
    const std::vector<std::pair<std::string, std::string>> &fields) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    auto encode = [](std::string_view text, std::string *out) {
        for (unsigned char character : text) {
            if (std::isalnum(character) || character == '-' || character == '_' ||
                character == '.' || character == '~')
                out->push_back(static_cast<char>(character));
            else if (character == ' ')
                out->push_back('+');
            else {
                out->push_back('%');
                out->push_back(kHex[character >> 4]);
                out->push_back(kHex[character & 15]);
            }
        }
    };
    std::string body;
    for (const auto &[name, value] : fields) {
        if (!body.empty()) body.push_back('&');
        encode(name, &body);
        body.push_back('=');
        encode(value, &body);
    }
    return body;
}

std::string signInFormBody(const std::wstring &nameOrEmail,
                            const std::wstring &password,
                            const std::string &csrfKey) {
    const std::string referrer = utf8(L"https://vpuniverse.com/");
    return formEncode({
        {"login__standard_submitted", "1"},
        {"_processLogin", "usernamepassword"},
        {"csrfKey", csrfKey},
        {"auth", utf8(std::wstring(trimWide(nameOrEmail)))},
        {"password", utf8(password)},
        {"remember_me", "1"},
        {"remember_me_checkbox", "1"},
        {"ref", base64Encode(reinterpret_cast<const std::uint8_t *>(referrer.data()),
                             referrer.size())},
    });
}

void absorbSetCookies(const std::vector<std::wstring> &setCookies,
                      CookieJar *jar) {
    if (!jar) return;
    for (const std::wstring &line : setCookies) {
        const std::wstring_view pair =
            trimWide(std::wstring_view(line).substr(0, line.find(L';')));
        const std::size_t equals = pair.find(L'=');
        if (equals == std::wstring_view::npos || equals == 0) continue;
        const std::wstring name(trimWide(pair.substr(0, equals)));
        const std::wstring value(trimWide(pair.substr(equals + 1)));
        if (value.empty() || value == L"deleted")
            jar->erase(name);
        else
            (*jar)[name] = value;
    }
}

std::wstring cookieHeader(const CookieJar &jar) {
    std::wstring header;
    for (const auto &[name, value] : jar) {
        if (!header.empty()) header += L"; ";
        header += name + L"=" + value;
    }
    return header.empty() ? std::wstring() : L"Cookie: " + header;
}

bool jarMarksSignedIn(const CookieJar &jar) {
    /* These are local session markers. Expiry and download authorization
     * still have to be checked against the site's response. */
    const auto member = jar.find(L"ips4_member_id");
    if (member != jar.end() && !member->second.empty() && member->second != L"0")
        return true;
    const auto key = jar.find(L"ips4_login_key");
    return key != jar.end() && !key->second.empty();
}

std::wstring downloadUrlFor(std::wstring_view pageUrl) {
    std::wstring url(trimWide(pageUrl));
    const std::size_t fragment = url.find(L'#');
    if (fragment != std::wstring::npos) url.resize(fragment);
    if (url.empty()) return {};
    url += url.find(L'?') == std::wstring::npos ? L"?do=download" : L"&do=download";
    return url;
}

std::wstring attachmentFileName(std::wstring_view contentDisposition) {
    /* RFC 6266: filename*=UTF-8''percent-encoded wins over filename="...". */
    std::size_t position = 0;
    std::wstring plain;
    while (position < contentDisposition.size()) {
        std::size_t next = contentDisposition.find(L';', position);
        if (next == std::wstring_view::npos) next = contentDisposition.size();
        const std::wstring_view part =
            trimWide(contentDisposition.substr(position, next - position));
        position = next + 1;
        const std::size_t equals = part.find(L'=');
        if (equals == std::wstring_view::npos) continue;
        const std::wstring_view key = trimWide(part.substr(0, equals));
        std::wstring_view value = trimWide(part.substr(equals + 1));
        if (startsWithIgnoringCase(key, L"filename*")) {
            const std::size_t charsetEnd = value.find(L"''");
            if (charsetEnd != std::wstring_view::npos)
                value = value.substr(charsetEnd + 2);
            return safeFileName(percentDecode(value));
        }
        if (startsWithIgnoringCase(key, L"filename")) {
            if (value.size() >= 2 && value.front() == L'"' && value.back() == L'"')
                value = value.substr(1, value.size() - 2);
            plain = safeFileName(std::wstring(value));
        }
    }
    return plain;
}

bool protectForCurrentUser(const std::string &plain, std::string *base64,
                           std::wstring *error) {
    return protected_data::protect(plain, base64, error);
}

bool unprotectForCurrentUser(const std::string &base64, std::string *plain,
                             std::wstring *error) {
    return protected_data::unprotect(base64, plain, error);
}

Session::Session(std::wstring stateDirectory, Provider provider)
    : provider_(provider), stateDirectory_(std::move(stateDirectory)) {}

std::wstring Session::sessionFilePath() const {
    return stateDirectory_.empty() ? std::wstring()
                                   : joinPath(stateDirectory_, provider_ == Provider::VPForums ? L"vpforums-session.json" : kSessionFileName);
}

void Session::load() {
    jar_.clear();
    accountName_.clear();
    const std::wstring path = sessionFilePath();
    if (path.empty() || !regularFile(path)) return;
    std::ifstream input(fs::path(path), std::ios::binary);
    std::string bytes((std::istreambuf_iterator<char>(input)), {});
    json::Value document;
    if (!json::parse(bytes, &document) || !document.isObject()) return;
    const json::Value *account = document.find("account");
    const json::Value *cookies = document.find("cookies_protected");
    if (!cookies || !cookies->isString()) return;
    std::string plain;
    if (!unprotectForCurrentUser(cookies->string(), &plain, nullptr)) return;
    json::Value jarDocument;
    if (!json::parse(plain, &jarDocument) || !jarDocument.isObject()) return;
    for (const auto &[name, value] : jarDocument.object())
        if (value.isString()) jar_[wide(name)] = wide(value.string());
    if (account && account->isString()) accountName_ = wide(account->string());
    if (!signedIn()) {
        jar_.clear();
        accountName_.clear();
    }
}

bool Session::signedIn() const {
    return provider_ == Provider::VPUniverse ? jarMarksSignedIn(jar_)
        : provider_ == Provider::VPForums && !accountName_.empty() && !jar_.empty();
}

bool Session::store(std::wstring *error) const {
    const std::wstring path = sessionFilePath();
    if (path.empty()) {
        setError(error, L"The Kiki data folder is unavailable.");
        return false;
    }
    json::Value::Object cookies;
    for (const auto &[name, value] : jar_)
        cookies[utf8(name)] = json::Value(utf8(value));
    std::string protectedCookies;
    if (!protectForCurrentUser(json::encode(json::Value(std::move(cookies))),
                               &protectedCookies, error))
        return false;
    const std::string bytes = json::encode(json::Value(json::Value::Object{
        {"schema", json::Value(json::Number{"1"})},
        {"account", json::Value(utf8(accountName_))},
        {"cookies_protected", json::Value(protectedCookies)}})) + "\n";
    std::error_code ignored;
    fs::create_directories(fs::path(stateDirectory_), ignored);
    return writeTextFile(path, bytes, error);
}

bool Session::signOut(std::wstring *error) {
    const std::wstring path = sessionFilePath();
    if (!path.empty() && !DeleteFileW(path.c_str())) {
        const DWORD code = GetLastError();
        if (code != ERROR_FILE_NOT_FOUND && code != ERROR_PATH_NOT_FOUND) {
            setError(error, L"Cannot remove the saved " + std::wstring(providerName(provider_)) + L" sign-in: " + windowsError(code));
            return false;
        }
    }
    jar_.clear();
    accountName_.clear();
    if (error) error->clear();
    return true;
}

bool Session::signIn(const std::wstring &nameOrEmail,
                     const std::wstring &password, std::wstring *error, const SignInLog &log) {
    if (provider_ == Provider::VPForums) return signInVpForums(nameOrEmail, password, error, log);
    using namespace download_detail;
    auto trace = [&](const std::wstring &text) {
        if (log) log(L"[download-account] provider=VPUniverse " + text);
    };
    auto fail = [&](const std::wstring &message) {
        trace(L"result=failure " + message);
        setError(error, message);
        return false;
    };
    std::vector<std::string> secrets{utf8(nameOrEmail),
        utf8(std::wstring(trimWide(nameOrEmail))), utf8(password)};
    trace(L"stage=begin");
    if (trimWide(nameOrEmail).empty() || password.empty()) {
        setError(error, L"Enter the VPUniverse name or email and password.");
        return false;
    }
    CookieJar jar;

    /* Step 1: the login page hands out the CSRF key and the session cookie
     * the key is bound to. */
    InternetHandle session, connection, request;
    HttpResponse response;
    HttpExchange page;
    page.manageCookiesManually = true;
    page.acceptAnyStatus = true;
    trace(L"stage=login-page request=GET");
    if (!exchange(kLoginUrl, page, &session, &connection, &request, &response, error))
        return fail(L"VPUniverse login-page transport: " + (error ? *error : L"request failed"));
    std::string html;
    if (!readBody(request.value, kMaximumPageBytes, &html, error))
        return fail(L"VPUniverse login-page body: " + (error ? *error : L"read failed"));
    absorbSetCookies(response.setCookies, &jar);
    for (const auto &[name, value] : jar) secrets.push_back(utf8(value));
    const std::string csrfKey = extractCsrfKey(html);
    secrets.push_back(csrfKey);
    std::wstring mitigation;
    queryHeader(request.value, L"cf-mitigated", &mitigation);
    const bool challenged = mitigation == L"challenge";
    trace(L"stage=login-page status=" + std::to_wstring(response.status) +
          L" bytes=" + std::to_wstring(html.size()) +
          L" challenge=" + (challenged ? L"yes" : L"no") +
          L" csrf=" + (csrfKey.empty() ? L"absent" : L"present") +
          L" cookies=" + std::to_wstring(jar.size()) +
          L" password_selector_on_page=" +
          (html.find("_processLogin") == std::string::npos ? L"absent" : L"present"));
    if (challenged || response.status != 200)
        return fail(signInFailure(L"login page", response.status, challenged,
                                  extractSignInError(html, secrets), !csrfKey.empty()));
    if (csrfKey.empty()) {
        const auto siteError = extractSignInError(html, secrets);
        return fail(siteError.empty()
            ? L"VPUniverse login page (HTTP 200): no CSRF key was provided; no credentials were submitted."
            : signInFailure(L"login page", response.status, false, siteError, false));
    }

    /* The password handler requires _processLogin. A live 2026-09-09
     * attempt returned HTTP 301 with member cookies after adding it;
     * without it the site returned the login form with HTTP 200. */
    HttpExchange post;
    post.verb = L"POST";
    post.headers = {L"Content-Type: application/x-www-form-urlencoded",
                    std::wstring(L"Referer: ") + kLoginUrl};
    const std::wstring cookies = cookieHeader(jar);
    if (!cookies.empty()) post.originHeaders.push_back(cookies);
    post.body = signInFormBody(nameOrEmail, password, csrfKey);
    post.followRedirects = false;
    post.acceptAnyStatus = true;
    post.manageCookiesManually = true;
    InternetHandle postSession, postConnection, postRequest;
    HttpResponse postResponse;
    trace(L"stage=submit request=POST form=login__standard_submitted password_selector_sent=yes");
    if (!exchange(kLoginUrl, post, &postSession, &postConnection, &postRequest,
                  &postResponse, error))
        return fail(L"VPUniverse submit transport: " + (error ? *error : L"request failed"));
    std::string postHtml;
    if (!readBody(postRequest.value, kMaximumPageBytes, &postHtml, error))
        return fail(L"VPUniverse submit body: " + (error ? *error : L"read failed"));
    absorbSetCookies(postResponse.setCookies, &jar);
    for (const auto &[name, value] : jar) secrets.push_back(utf8(value));
    const auto returnedCsrf = extractCsrfKey(postHtml);
    secrets.push_back(returnedCsrf);
    mitigation.clear();
    queryHeader(postRequest.value, L"cf-mitigated", &mitigation);
    const bool postChallenged = mitigation == L"challenge";
    const bool signedIn = jarMarksSignedIn(jar);
    const auto siteError = extractSignInError(postHtml, secrets);
    trace(L"stage=submit status=" + std::to_wstring(postResponse.status) +
          L" bytes=" + std::to_wstring(postHtml.size()) +
          L" challenge=" + (postChallenged ? L"yes" : L"no") +
          L" csrf=" + (returnedCsrf.empty() ? L"absent" : L"present") +
          L" cookies=" + std::to_wstring(jar.size()) +
          L" signed_in_marker=" + (signedIn ? L"present" : L"absent"));
    if (!signedIn)
        return fail(signInFailure(L"sign-in submission", postResponse.status,
                                  postChallenged, siteError, !returnedCsrf.empty()));
    jar_ = std::move(jar);
    accountName_ = std::wstring(trimWide(nameOrEmail));
    trace(L"stage=store-session");
    if (!store(error)) {
        jar_.clear();
        accountName_.clear();
        return fail(L"VPUniverse session storage: " + (error ? *error : L"save failed"));
    }
    trace(L"result=success");
    if (error) error->clear();
    return true;
}

bool Session::signInVpForums(const std::wstring &name, const std::wstring &password,
                              std::wstring *error, const SignInLog &log) {
    using namespace download_detail;
    constexpr wchar_t loginUrl[] = L"https://www.vpforums.org/index.php?app=core&module=global&section=login";
    auto trace = [&](const std::wstring &message) {
        if (log) log(L"[download-account] provider=VPForums " + message);
    };
    auto fail = [&](const std::wstring &message) {
        setError(error, message); trace(L"result=failure " + message); return false;
    };
    if (trimWide(name).empty() || password.empty())
        return fail(L"Enter the VPForums name and password.");
    CookieJar cookies;
    std::vector<std::string> secrets{utf8(name), utf8(password)};
    auto rememberCookies = [&](const HttpResponse &response) {
        absorbSetCookies(response.setCookies, &cookies);
        for (const auto &cookie : cookies) secrets.push_back(utf8(cookie.second));
    };
    auto siteFailure = [&](std::wstring_view stage, unsigned status, const std::string &html) {
        const auto detail = extractSignInError(html, secrets);
        return L"VPForums " + std::wstring(stage) + L" (HTTP " + std::to_wstring(status) + L"): " +
            (detail.empty() ? L"the site did not establish a signed-in session. Open the login page to check whether another step is required." : detail);
    };
    HttpExchange options;
    options.followRedirects = false;
    options.manageCookiesManually = true;
    options.acceptAnyStatus = true;
    InternetHandle session, connection, request;
    HttpResponse response;
    if (!exchange(loginUrl, options, &session, &connection, &request, &response, error))
        return fail(L"VPForums login-page transport: " + (error ? *error : L"request failed"));
    std::string html;
    if (!readBody(request.value, kMaximumPageBytes, &html, error))
        return fail(L"VPForums login-page body: " + (error ? *error : L"response read failed"));
    rememberCookies(response);
    const auto key = hiddenFormValue(html, "auth_key");
    secrets.push_back(key);
    trace(L"stage=login-page status=" + std::to_wstring(response.status) +
          L" token=" + (key.empty() ? L"absent" : L"present"));
    if (response.status != 200 || key.empty()) return fail(siteFailure(L"login page", response.status, html));
    options.verb = L"POST";
    options.headers = {L"Content-Type: application/x-www-form-urlencoded", std::wstring(L"Referer: ") + loginUrl};
    options.originHeaders = {cookieHeader(cookies)};
    options.body = formEncode({{"auth_key", key}, {"ips_username", utf8(name)},
                               {"ips_password", utf8(password)}, {"rememberMe", "1"}});
    if (!exchange(std::wstring(loginUrl) + L"&do=process", options, &session, &connection, &request, &response, error))
        return fail(L"VPForums sign-in transport: " + (error ? *error : L"request failed"));
    if (!readBody(request.value, kMaximumPageBytes, &html, error))
        return fail(L"VPForums sign-in response body: " + (error ? *error : L"response read failed"));
    rememberCookies(response);
    trace(L"stage=submit status=" + std::to_wstring(response.status));
    if (response.status != 200 && response.status != 301 && response.status != 302 && response.status != 303)
        return fail(siteFailure(L"sign-in submission", response.status, html));
    const auto submissionError = extractSignInError(html, secrets);
    // An independent authenticated page verifies the returned session. VPForums
    // may answer the POST with an intermediate page rather than a redirect.
    options.verb = L"GET"; options.body.clear(); options.headers.clear();
    options.originHeaders = {cookieHeader(cookies)};
    std::wstring url = L"https://www.vpforums.org/index.php";
    bool verified = false;
    for (unsigned hop = 0; hop < 5; ++hop) {
        options.originHeaders = {cookieHeader(cookies)};
        if (!exchange(url, options, &session, &connection, &request, &response, error))
            return fail(L"VPForums session verification transport: " + (error ? *error : L"request failed"));
        rememberCookies(response);
        trace(L"stage=verify-session status=" + std::to_wstring(response.status));
        if (response.status == 301 || response.status == 302 || response.status == 303) {
            std::wstring location; queryHeader(request.value, L"Location", &location);
            url = resolveUrl(url, location);
            if (providerForUrl(url) != Provider::VPForums) return fail(L"VPForums redirected session verification outside its site.");
            continue;
        }
        if (!readBody(request.value, kMaximumPageBytes, &html, error))
        return fail(L"VPForums session verification body: " + (error ? *error : L"response read failed"));
        verified = response.status == 200 && vpForumsSignedInPage(html) && !cookies.empty();
        break;
    }
    if (!verified) return fail(submissionError.empty() ? siteFailure(L"session verification", response.status, html) : L"VPForums: " + submissionError);
    const auto previousCookies = jar_;
    const auto previousAccount = accountName_;
    jar_ = std::move(cookies); accountName_ = std::wstring(trimWide(name));
    if (!store(error)) {
        jar_ = previousCookies; accountName_ = previousAccount;
        return fail(L"VPForums session storage: " + (error ? *error : L"save failed"));
    }
    if (error) error->clear();
    trace(L"result=success session=encrypted");
    return true;
}

bool Session::refresh(std::wstring *error, const SignInLog &log) {
    using namespace download_detail;
    const std::wstring site = providerName(provider_);
    auto trace = [&](const std::wstring &text) {
        if (log) log(L"[download-account] provider=" + site + L" stage=refresh " + text);
    };
    if (!signedIn()) { setError(error, L"Not signed in to " + site + L"."); return false; }
    std::wstring url = provider_ == Provider::VPForums ? L"https://www.vpforums.org/index.php"
                                                       : L"https://vpuniverse.com/";
    InternetHandle session, connection, request;
    HttpResponse response;
    std::string html;
    for (unsigned hop = 0; hop < 5; ++hop) {
        HttpExchange get;
        get.acceptAnyStatus = true;
        get.followRedirects = false;
        get.manageCookiesManually = true;
        get.originHeaders = {cookieHeader(jar_)};
        if (!exchange(url, get, &session, &connection, &request, &response, error)) {
            trace(L"result=failure transport " + (error ? *error : std::wstring()));
            return false;
        }
        absorbSetCookies(response.setCookies, &jar_);
        if (response.status == 301 || response.status == 302 || response.status == 303 ||
            response.status == 307 || response.status == 308) {
            std::wstring location;
            queryHeader(request.value, L"Location", &location);
            url = forum::resolveUrl(url, location);
            if (forum::providerForUrl(url) != provider_) {
                setError(error, site + L" redirected outside its site.");
                trace(L"result=failure off-site redirect");
                return false;
            }
            continue;
        }
        if (!readBody(request.value, kMaximumPageBytes, &html, error)) {
            trace(L"result=failure body " + (error ? *error : std::wstring()));
            return false;
        }
        break;
    }
    if (response.status != 200) {
        std::vector<std::string> secrets;
        for (const auto &cookie : jar_) secrets.push_back(utf8(cookie.second));
        const auto detail = extractSignInError(html, secrets);
        setError(error, site + L" answered HTTP " + std::to_wstring(response.status) +
                        (detail.empty() ? L"." : L": " + detail));
        trace(L"result=failure status=" + std::to_wstring(response.status));
        return false;
    }
    const bool member = provider_ == Provider::VPForums ? vpForumsSignedInPage(html)
                                                        : jarMarksSignedIn(jar_);
    if (!member) {
        signOut(nullptr);
        setError(error, site + L" no longer recognizes the saved sign-in. Sign in to " + site +
                        L" again from Download accounts.");
        trace(L"result=stale page=guest");
        return false;
    }
    if (!store(error)) { trace(L"result=failure store"); return false; }
    trace(L"result=success page=member");
    if (error) error->clear();
    return true;
}

bool Session::downloadFile(const std::wstring &pageUrl,
                           const std::wstring &destinationPath,
                           std::wstring *serverFileName, const DownloadProgress &progress,
                           std::wstring *error, forum::DownloadPage *choice,
                           const SignInLog &log, forum::DownloadFlow *flow) {
    constexpr std::uint64_t maximumBytes = 2ULL * 1024 * 1024 * 1024;
    using namespace download_detail;
    const std::wstring site = providerName(provider_);
    std::wstring localError;
    if (!error) error = &localError;
    bool completed = false;
    std::uint64_t total = 0;
    struct CompletionLog {
        const SignInLog &log;
        const std::wstring &site;
        const bool &completed;
        const std::uint64_t &bytes;
        const std::wstring &error;
        const forum::DownloadPage *choice;
        ~CompletionLog() {
            if (log) log(L"[download-account] provider=" + site + L" stage=download result=" +
                std::wstring(completed ? L"success" : choice && choice->kind == DownloadPage::Kind::External ? L"external-handoff" : choice && !choice->choices.empty() ? L"awaiting-asset" : L"failure") +
                L" bytes=" + std::to_wstring(bytes) + (error.empty() ? L"" : L" " + error));
        }
    } completion{log, site, completed, total, *error, choice};
    forum::DownloadFlow localFlow;
    if (!flow) flow = &localFlow;
    if (serverFileName) serverFileName->clear();
    if (choice) *choice = {};
    if (error) error->clear();
    if (!signedIn()) {
        setError(error, L"Sign in to " + site + L" before downloading.");
        return false;
    }
    const auto provider = provider_;
    if ((forum::providerForUrl(pageUrl) != provider && !web_download::megaLink(pageUrl)) || destinationPath.empty() || regularFile(destinationPath)) {
        setError(error, L"The download URL or destination is invalid or already exists.");
        return false;
    }
    std::wstring url = pageUrl;
    InternetHandle session, connection, request;
    HttpResponse response;
    bool receivedFile = false;
    for (unsigned step = 0; step < 16; ++step) {
        if (progress && !progress(0, 0)) { setError(error, L"The download was cancelled."); return false; }
        /* The page this step was reached from, including the pack page when
         * a chosen asset resumes the flow. */
        const std::wstring referer = flow->visited.empty() ? std::wstring() : flow->visited.back();
        if (!flow->visit(url, error)) return false;
        // MEGA files are decrypted by its web app. Never send forum cookies,
        // fetch its HTML as an archive, or expose its key in HTTP diagnostics.
        if (web_download::megaLink(url)) {
            if (choice) { choice->kind = DownloadPage::Kind::External; choice->nextUrl = url; }
            else setError(error, L"This file is hosted on MEGA. Open it in a browser to download.");
            return false;
        }
        HttpExchange get;
        get.acceptAnyStatus = true;
        get.followRedirects = false;
        get.manageCookiesManually = true;
        const bool trusted = forum::providerForUrl(url) == provider;
        if (trusted) {
            get.originHeaders = {cookieHeader(jar_)};
            /* A browser arrives at each download step from the previous page
             * and forum hotlink protection can refuse a bare request. Same
             * site only, and as an origin header so it never leaves it. */
            if (forum::providerForUrl(referer) == provider)
                get.originHeaders.push_back(L"Referer: " + referer);
        }
        if (!exchange(url, get, &session, &connection, &request, &response, error)) return false;
        if (trusted) {
            absorbSetCookies(response.setCookies, &jar_);
            if (!store(error)) return false;
        }
        if (log) log(L"[download-account] provider=" + site + L" stage=download step=" +
                     std::to_wstring(flow->visited.size()) + L" do=" + queryValue(url, L"do") +
                     L" status=" + std::to_wstring(response.status));
        if (response.status == 301 || response.status == 302 || response.status == 303 || response.status == 307 || response.status == 308) {
            std::wstring location;
            queryHeader(request.value, L"Location", &location);
            url = forum::resolveUrl(url, location);
            if (url.empty()) { setError(error, site + L" returned an invalid download redirect."); return false; }
            continue;
        }
        if (startsWithIgnoringCase(response.contentType, L"text/html") || response.status != 200) {
            std::string html;
            if (!readBody(request.value, 4 * 1024 * 1024, &html, error)) return false;
            if (response.status == 200 && trusted) {
                /* Whether the site rendered this page for a member: a refusal
                 * on the next step with a guest page here means the saved
                 * session was not honoured, not that the account lacks rights. */
                if (provider == Provider::VPForums) {
                    const bool member = forum::vpForumsSignedInPage(html);
                    if (log) log(L"[download-account] provider=" + site + L" stage=download page=" +
                                 (member ? L"member" : L"guest") + L" " +
                                 forum::describeDownloadPage(provider, url, html));
                    /* Sent with member cookies yet rendered for a guest: the
                     * site no longer honours them (a browser sign-in issues
                     * a fresh login key, retiring the one saved here). The
                     * download step would only refuse; a new sign-in is the
                     * fix, so the stale session goes now. */
                    if (!member) {
                        signOut(nullptr);
                        setError(error, site + L" no longer recognizes the saved sign-in; the page loaded as a guest. Sign in to " + site + L" again to download.");
                        return false;
                    }
                }
                auto page = forum::parseDownloadPage(provider, url, html);
                if (page.kind == forum::DownloadPage::Kind::ChooseFile) {
                    if (choice) { *choice = std::move(page); return false; }
                    setError(error, L"Choose an asset from the site's download list."); return false;
                }
                if (page.kind == forum::DownloadPage::Kind::Continue || page.kind == forum::DownloadPage::Kind::Confirm) {
                    url = std::move(page.nextUrl); continue;
                }
            }
            std::vector<std::string> secrets;
            for (const auto &cookie : jar_) secrets.push_back(utf8(cookie.second));
            const auto detail = extractSignInError(html, secrets);
            setError(error, site + L" download returned HTTP " + std::to_wstring(response.status) +
                           (detail.empty() ? L" without a downloadable file. Open the page to check sign-in, download limits, or access requirements." : L": " + detail));
            return false;
        }
        receivedFile = true;
        break;
    }
    if (!receivedFile) { setError(error, site + L" exceeded the download page limit."); return false; }
    if (response.hasContentLength && response.contentLength > maximumBytes) {
        setError(error, L"The download is larger than Gadget allows.");
        return false;
    }
    HANDLE file = CreateFileW(destinationPath.c_str(), GENERIC_WRITE, 0, nullptr,
                              CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        setError(error, L"Cannot create the download file: " +
                            windowsError(GetLastError()));
        return false;
    }
    bool ok = true;
    std::array<char, 64 * 1024> buffer{};
    while (ok) {
        DWORD read = 0;
        ok = readChunk(request.value, &buffer, &read, error);
        if (!ok || !read) break;
        if (read > maximumBytes || total > maximumBytes - read) {
            setError(error, L"The download exceeds its size limit.");
            ok = false;
            break;
        }
        DWORD written = 0;
        if (!WriteFile(file, buffer.data(), read, &written, nullptr) || written != read) {
            setError(error, L"Cannot write the download: " + windowsError(GetLastError()));
            ok = false;
            break;
        }
        total += read;
        if (progress && !progress(total, response.hasContentLength ? response.contentLength : 0)) {
            setError(error, L"The download was cancelled.");
            ok = false;
        }
    }
    if (ok && !total) {
        setError(error, site + L" returned an empty file.");
        ok = false;
    }
    if (ok && response.hasContentLength && total != response.contentLength) {
        setError(error, L"The download ended before the complete file arrived (received " +
                        std::to_wstring(total) + L" of " + std::to_wstring(response.contentLength) + L" bytes).");
        ok = false;
    }
    if (ok && !FlushFileBuffers(file)) {
        setError(error, L"Cannot finish saving the download: " + windowsError(GetLastError()));
        ok = false;
    }
    CloseHandle(file);
    if (!ok) {
        DeleteFileW(destinationPath.c_str());
        return false;
    }
    if (serverFileName) {
        *serverFileName = attachmentFileName(response.contentDisposition);
        if (serverFileName->empty())
            *serverFileName = percentDecode(lastPathSegment(response.finalUrl));
    }
    completed = true;
    if (error) error->clear();
    return true;
}

}  // namespace kiki::native::forum
