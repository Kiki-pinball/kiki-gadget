#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "PermissionContacts.h"
#include "TablePermissions.h"
#include "modules/launchpad/backglass/ForumDownloadPage.h"
#include "modules/updates/download/WindowsHttpRequest.h"
#include "platform/windows/PortableEnvironment.h"

namespace kiki::native::table_permissions {
namespace {

bool validId(std::wstring_view id) {
    return !id.empty() && id.front() != L'0' && id.size() <= 10 &&
           id.find_first_not_of(L"0123456789") == id.npos;
}

std::wstring escaped(const std::wstring &name) {
    static constexpr wchar_t hex[] = L"0123456789ABCDEF";
    std::wstring result;
    for (unsigned char c : utf8(name)) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~') result += c;
        else {
            result += L'%';
            result += hex[c >> 4];
            result += hex[c & 15];
        }
    }
    return result;
}

} // namespace

const wchar_t *Recipient::site() const {
    switch (forum) {
    case Forum::Forums: return L"VPForums";
    case Forum::Nirvana: return L"Pinball Nirvana";
    default: return L"VPUniverse";
    }
}

std::wstring Recipient::composer() const {
    // Never include the draft, notes or other table data in the URL.
    if (forum == Forum::Nirvana) return L"https://pinballnirvana.com/forums/conversations/add";
    if (forum == Forum::Forums) {
        std::wstring url = L"https://www.vpforums.org/index.php?app=members&module=messaging&section=send&do=form";
        if (validId(memberId)) url += L"&fromMemberID=" + memberId;
        return url;
    }
    std::wstring url = L"https://vpuniverse.com/messenger/compose/";
    if (validId(memberId)) url += L"?to=" + memberId;
    return url;
}

Recipient defaultRecipient(std::wstring_view releaseUrl) {
    const auto page = vps_feedback::communityPage(releaseUrl);
    if (page.site == L"VPForums") return {Forum::Forums, {}, {}};
    if (page.site == L"Pinball Nirvana") return {Forum::Nirvana, {}, {}};
    return {};
}

Recipient fromProfile(std::wstring_view link) {
    if (link.size() > 2048 || link.find_first_of(L"\\\" \t\r\n") != link.npos ||
        link.find(L'\0') != link.npos) return {};
    const auto provider = forum::providerForUrl(link);
    if (provider == forum::Provider::None) return {};
    const auto start = link.find_first_of(L"/?#", 8);
    if (start == link.npos || link[start] != L'/') return {};
    auto path = link.substr(start);
    path = path.substr(0, path.find(L'#'));
    if (provider == forum::Provider::VPUniverse) {
        constexpr std::wstring_view prefix = L"/profile/";
        if (path.substr(0, prefix.size()) != prefix) return {};
        auto slug = path.substr(prefix.size());
        slug = slug.substr(0, slug.find(L'?'));
        if (!slug.empty() && slug.back() == L'/') slug.remove_suffix(1);
        const auto split = slug.find(L'-');
        const auto id = slug.substr(0, split);
        if (!validId(id) || split == slug.npos || split+1 == slug.size() ||
            slug.find_first_of(L"/:<>@&=") != slug.npos || slug.find(L"..") != slug.npos) return {};
        // Keep the public slug for review, never pass a query through.
        return {Forum::Universe, std::wstring(id), L"https://vpuniverse.com/profile/" + std::wstring(slug) + L"/"};
    }
    constexpr std::wstring_view prefix = L"/index.php?";
    if (path.substr(0, prefix.size()) != prefix) return {};
    path.remove_prefix(prefix.size());
    std::wstring id;
    for (;;) {
        const auto end = path.find(L'&');
        auto pair = path.substr(0, end);
        if (pair.substr(0, 9) == L"showuser=") {
            if (!id.empty() || !validId(pair.substr(9))) return {};
            id = pair.substr(9);
        } else if (pair != L"app=members" && pair != L"module=profile") return {};
        if (end == path.npos) break;
        path.remove_prefix(end + 1);
    }
    if (id.empty()) return {};
    return {Forum::Forums, id, L"https://www.vpforums.org/index.php?showuser=" + id};
}

std::wstring memberName(const std::wstring &author) {
    // The same team credited as VPW in the VPS browser publishes on
    // VPUniverse as VPinWorkshop. Don't infer handles for other groups.
    const auto name = displayName(author);
    return name == L"VPW" ? L"VPinWorkshop" : name;
}

std::wstring memberSearch(const std::wstring &author) {
    const auto query = escaped(memberName(author));
    if (query.empty() || query.size() > 1500) return {};
    return L"https://vpuniverse.com/search/?q=" + query + L"&type=core_members";
}

Recipient exactMember(std::string_view html, const std::wstring &author) {
    // A spreadsheet credit is a display name, not proof of identity. Only
    // suggest an exact, unambiguous member for the table maker to review.
    Recipient match;
    const auto name = memberName(author);
    for (const auto &candidate : forum::vpUniverseMembers(html)) {
        if (!sameName(displayName(candidate.name), name)) continue;
        auto found = fromProfile(candidate.url);
        if (found.forum != Forum::Universe || !found.addressed() ||
            (match.addressed() && found.memberId != match.memberId)) return {};
        match = std::move(found);
    }
    return match;
}

bool findMember(const std::wstring &author, const std::atomic<bool> &cancelled, Recipient &candidate) {
    namespace http = download_detail;
    candidate = {};
    const auto url = memberSearch(author);
    if (url.empty() || cancelled) return false;
    // One public GET, without the download account or any message content.
    http::InternetHandle session, connection, request;
    http::HttpExchange options;
    options.followRedirects = false;
    options.manageCookiesManually = true;
    std::string html;
    if (!http::exchange(url, options, &session, &connection, &request, nullptr, nullptr) ||
        cancelled || !http::readBody(request.value, 2*1024*1024, &html, nullptr) || cancelled) return false;
    candidate = exactMember(html, author);
    return true;
}

} // namespace kiki::native::table_permissions
