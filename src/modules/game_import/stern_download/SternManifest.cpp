#include "SternManifest.h"

#include "modules/updates/download/WindowsHttpRequest.h"
#include "platform/windows/PortableEnvironment.h"

#include <algorithm>
#include <cstring>
#include <regex>

namespace kiki::native::stern_manifest {
namespace {

constexpr std::string_view kImagePrefix =
    "https://f002.backblazeb2.com/file/gamecode/";

std::string htmlText(std::string value) {
    const std::pair<const char *, const char *> entities[] = {
        {"&amp;", "&"}, {"&#8211;", "-"}, {"&#8212;", "-"},
        {"&ndash;", "-"}, {"&mdash;", "-"}, {"&nbsp;", " "}};
    for (const auto &[from, to] : entities) {
        std::size_t at = 0;
        while ((at = value.find(from, at)) != std::string::npos) {
            value.replace(at, std::strlen(from), to);
            at += std::strlen(to);
        }
    }
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

bool parseImage(const std::string &url, const std::string &label,
                stern::SdImage *image) {
    static const std::regex file(
        R"(^([A-Za-z0-9_]+)-(\d+(?:_\d+)*)(?:_spike([0-9]+))?\.Release\.(\d+G)\.sdcard(-secure)?\.raw\.zip$)");
    if (url.size() < kImagePrefix.size() ||
        url.compare(0, kImagePrefix.size(), kImagePrefix) != 0)
        return false;
    const std::size_t slash = url.find_last_of('/');
    if (slash == std::string::npos) return false;
    std::smatch match;
    const std::string fileName = url.substr(slash + 1);
    if (!std::regex_match(fileName, match, file)) return false;
    std::string version = match[2].str();
    std::replace(version.begin(), version.end(), '_', '.');
    std::wstring text = wide(htmlText(label));
    std::wstring edition;
    const std::pair<const wchar_t *, const wchar_t *> suffixes[] = {
        {L" Premium v", L"Pre"}, {L" Limited Edition v", L"LE"},
        {L" LE v", L"LE"}, {L" Pro v", L"Pro"}};
    for (const auto &[suffix, value] : suffixes) {
        const std::size_t at = text.rfind(suffix);
        if (at == std::wstring::npos) continue;
        edition = value;
        text.resize(at);
        break;
    }
    if (text.empty()) text = wide(match[1].str());
    image->gameId = wide(match[1].str());
    image->version = wide(version);
    image->secure = match[5].matched;
    image->platform = match[3].matched ? L"spike" + wide(match[3].str())
                                      : std::wstring(stern::sdImagePlatform(image->secure));
    if (!stern::supportsSdImage(image->platform, image->secure)) return false;
    image->edition = edition;
    image->title = text;
    image->url = wide(url);
    image->sizeLabel = wide(match[4].str());
    return true;
}

}  // namespace

bool parseSdCardsHtml(std::string_view html,
                      std::vector<stern::SdImage> *images,
                      std::wstring *error) {
    if (!images) return false;
    images->clear();
    static const std::regex anchor(
        R"anchor(<a\b[^>]*\bdata-url\s*=\s*"([^"]+)"[^>]*>([^<]*)</a>)anchor",
        std::regex_constants::icase);
    const std::string page(html);
    // Premium and LE anchors name one shared file; keep one row per edition,
    // as the embedded catalog does, so the download plan can collapse them.
    std::vector<std::pair<std::string, std::wstring>> seen;
    for (std::sregex_iterator it(page.begin(), page.end(), anchor), end;
         it != end; ++it) {
        stern::SdImage image;
        const std::string url = htmlText((*it)[1].str());
        if (!parseImage(url, (*it)[2].str(), &image)) continue;
        const auto key = std::make_pair(url, image.edition);
        if (std::find(seen.begin(), seen.end(), key) != seen.end()) continue;
        seen.push_back(key);
        images->push_back(std::move(image));
    }
    if (images->empty()) {
        if (error) *error =
            L"Stern's SD-card page did not contain a recognized public image link. No releases were added.";
        return false;
    }
    if (error) error->clear();
    return true;
}

bool fetchSdCards(std::vector<stern::SdImage> *images, std::wstring *error) {
    if (!images) return false;
    download_detail::InternetHandle session, connection, request;
    download_detail::HttpExchange exchange;
    exchange.allowSternHosts = true;
    exchange.headers = {L"Accept: text/html"};
    download_detail::HttpResponse response;
    if (!download_detail::exchange(kSdCardsUrl, exchange, &session, &connection,
                                   &request, &response, error))
        return false;
    std::string html;
    if (!download_detail::readBody(request.value, 4 * 1024 * 1024, &html, error))
        return false;
    return parseSdCardsHtml(html, images, error);
}

}  // namespace kiki::native::stern_manifest
