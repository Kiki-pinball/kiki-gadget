#include "VpsFeedback.h"
#include <algorithm>
#include <cwctype>

namespace kiki::native::vps_feedback {
namespace {
bool digits(std::wstring_view value) {
    return !value.empty() && value.size() < 20 && value.find_first_not_of(L"0123456789") == value.npos;
}
std::wstring_view queryValue(std::wstring_view query, std::wstring_view key) {
    while (!query.empty()) {
        const auto end = query.find(L'&');
        const auto pair = query.substr(0, end);
        if (pair.substr(0, key.size()) == key) return pair.substr(key.size());
        if (end == query.npos) break;
        query.remove_prefix(end + 1);
    }
    return {};
}
std::wstring_view segment(std::wstring_view path, std::wstring_view prefix) {
    if (path.substr(0, prefix.size()) != prefix) return {};
    path.remove_prefix(prefix.size());
    return path.substr(0, path.find(L'/'));
}
}

const wchar_t *noun(Kind kind) {
    switch (kind) {
    case Kind::Table: return L"table";
    case Kind::Backglass: return L"backglass";
    case Kind::Topper: return L"topper";
    case Kind::Rom: return L"ROM";
    }
    return L"download";
}

bool Page::hasTabs() const { return url.rfind(L"https://vpuniverse.com/files/file/", 0) == 0; }

std::wstring Page::link(Action action) const {
    if (!hasTabs() || action == Action::Page) return url;
    return url + (action == Action::Rate ? L"?tab=reviews#reviews" : L"?tab=comments#comments");
}

Page communityPage(std::wstring_view source) {
    if (source.size() > 2048 || source.find_first_of(L"\\\"\r\n\t") != source.npos ||
        source.find(L'\0') != source.npos) return {};
    auto address = source.substr(0, source.find(L'#'));
    if (address.substr(0, 8) == L"https://") address.remove_prefix(8);
    else if (address.substr(0, 7) == L"http://") address.remove_prefix(7);
    else return {};
    const auto slash = address.find(L'/');
    if (slash == address.npos) return {};
    std::wstring host(address.substr(0, slash));
    std::transform(host.begin(), host.end(), host.begin(), std::towlower);
    if (host.rfind(L"www.", 0) == 0) host.erase(0, 4);
    address.remove_prefix(slash);
    const auto split = address.find(L'?');
    auto path = address.substr(0, split);
    if (host == L"vpforums.org" && path == L"/index.php" && split != address.npos) {
        const auto file = queryValue(address.substr(split + 1), L"showfile=");
        if (digits(file)) return {L"https://www.vpforums.org/index.php?app=downloads&showfile=" +
                                  std::wstring(file), L"VPForums"};
        const auto topic = queryValue(address.substr(split + 1), L"showtopic=");
        if (file.empty() && digits(topic))
            return {L"https://www.vpforums.org/index.php?showtopic=" + std::wstring(topic), L"VPForums"};
    }
    if (host == L"vpuniverse.com") {
        if (path.substr(0, 14) == L"/forums/files/") path.remove_prefix(7);
        for (const auto prefix : {L"/files/file/", L"/forums/topic/"}) {
            const auto slug = segment(path, prefix);
            if (digits(slug.substr(0, slug.find(L'-'))))
                return {std::wstring(L"https://vpuniverse.com") + prefix + std::wstring(slug) + L"/", L"VPUniverse"};
        }
    }
    if (host == L"pinballnirvana.com") {
        const auto slug = segment(path, L"/forums/resources/");
        if (digits(slug.substr(slug.rfind(L'.') + 1)))
            return {L"https://pinballnirvana.com/forums/resources/" + std::wstring(slug) + L"/", L"Pinball Nirvana"};
    }
    if (host == L"vpdb.io" && !segment(path, L"/games/").empty() &&
        path.find(L"/releases/") != path.npos && path.find(L"..") == path.npos)
        return {L"https://vpdb.io" + std::wstring(path), L"VPDB"};
    return {};
}

Release describe(Kind kind, const backglass::BackglassOption &row) {
    Release release{kind, row.gameId, row.fileId, row.gameName, row.version, row.authors,
                    communityPage(row.pageUrl), {}, row.parentAuthors};
    if (release.page.url.empty()) release.page = communityPage(row.alternatePage);
    if (row.thumbnailUrl.rfind(backglass::kVpsSpreadsheetUrl, 0) == 0 &&
        row.thumbnailUrl.find_first_of(L"?#") == row.thumbnailUrl.npos)
        release.thumbnail = row.thumbnailUrl;
    return release;
}

std::wstring Release::creator() const {
    if (authors.empty()) return L"the creators";
    return authors.front() == L"VPW" ? L"VPin Workshop" : authors.front();
}

std::wstring Release::credit() const {
    if (authors.empty()) return L"Credits on the original release";
    auto name = L"By " + creator();
    if (authors.size() > 1) name += L"  +" + std::to_wstring(authors.size() - 1) + L" more";
    return name;
}

std::wstring Release::description() const {
    std::wstring label = kind == Kind::Table ? L"VPX" : noun(kind);
    if (!version.empty()) label += L" " + version;
    if (!page.site.empty()) label += L"  ·  " + page.site;
    return label;
}

bool Release::same(const Release &other) const {
    return kind == other.kind && gameId == other.gameId && fileId == other.fileId &&
           version == other.version && page.url == other.page.url;
}
} // namespace kiki::native::vps_feedback
