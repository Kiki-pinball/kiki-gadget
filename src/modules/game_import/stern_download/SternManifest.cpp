#include "SternManifest.h"
#include "../images/CardSupport.h"

#include "modules/updates/download/WindowsHttpRequest.h"
#include "platform/windows/PortableEnvironment.h"

#include <algorithm>
#include <cstring>
#include <regex>
#include <filesystem>
#include <fstream>
#include <set>
#include <tuple>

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
        {L" Premium", L"Pre"}, {L" Limited Edition", L"LE"},
        {L" LE", L"LE"}, {L" Pro", L"Pro"}};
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

constexpr size_t maxPage = 4 * 1024 * 1024;

std::filesystem::path cachePath(const std::wstring &directory) {
    return std::filesystem::path(directory) /
        (!card::hasFormat ? L"stern-sd-public.html" : L"stern-sd-full.html");
}

std::string readCache(const std::wstring &directory) {
    if (directory.empty()) return {};
    std::ifstream file(cachePath(directory), std::ios::binary | std::ios::ate);
    if (!file || file.tellg() <= 0 || file.tellg() > std::streamoff(maxPage)) return {};
    std::string data(static_cast<size_t>(file.tellg()), '\0');
    file.seekg(0);
    if (!file.read(data.data(), data.size())) return {};
    return data;
}

void saveCache(const std::wstring &directory, const std::string &data) {
    if (directory.empty() || data.empty() || data.size() > maxPage) return;
    std::error_code ec;
    const auto path = cachePath(directory);
    std::filesystem::create_directories(path.parent_path(), ec);
    if (ec) return;
    auto temp = path;
#ifdef _WIN32
    temp += L"." + std::to_wstring(GetCurrentProcessId());
#endif
    temp += ".tmp";
    std::ofstream file(temp, std::ios::binary | std::ios::trunc);
    file.write(data.data(), data.size());
    file.close();
    if (file) {
#ifdef _WIN32
        if (MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) return;
#else
        std::filesystem::rename(temp, path, ec);
        if (!ec) return;
#endif
    }
    std::filesystem::remove(temp, ec);
}

// Keep only public image anchors. New links replace earlier links for the
// same edition and card size. Keep older versions that disappear from the page.
bool parsePage(std::string_view html, std::vector<stern::SdImage> *images,
               std::wstring *error, std::string *anchors) {
    if (!images) return false;
    images->clear();
    static const std::regex anchor(
        R"anchor(<a\b[^>]*\bdata-url\s*=\s*"([^"]+)"[^>]*>([^<]*)</a>)anchor",
        std::regex_constants::icase);
    const std::string page(html);
    // Premium and LE anchors name one shared file; keep one row per edition,
    // as the embedded catalog does, so the download plan can collapse them.
    std::set<std::tuple<std::wstring, std::wstring, std::wstring, std::wstring, std::wstring>> seen;
    for (std::sregex_iterator it(page.begin(), page.end(), anchor), end;
         it != end; ++it) {
        stern::SdImage image;
        const std::string url = htmlText((*it)[1].str());
        if (!parseImage(url, (*it)[2].str(), &image)) continue;
        if (!seen.emplace(image.platform, image.gameId, image.version, image.edition, image.sizeLabel).second)
            continue;
        if (anchors)
            *anchors += "<a data-url=\"" + (*it)[1].str() + "\">" + (*it)[2].str() + "</a>\n";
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

}  // namespace

bool parseSdCardsHtml(std::string_view html, std::vector<stern::SdImage> *images,
                      std::wstring *error) {
    return parsePage(html, images, error, nullptr);
}

std::vector<stern::SdImage> cachedSdCards(const std::wstring &directory) {
    std::vector<stern::SdImage> images;
    parseSdCardsHtml(readCache(directory), &images, nullptr);
    return images;
}

std::vector<stern::SdImage> publisherImages(const std::vector<stern::SdImage> &releases) {
    // Prefer the current URL for a reissued card, preserving offline pins
    // only for byte sources we actually know. Match by directory since the
    // stored game ID can differ from the publisher's filename.
    std::vector<stern::SdImage> images;
    for (const auto &row : stern::sdImageCatalog()) {
        const auto directory = stern::imageGameDirectory(row);
        const bool replaced = std::any_of(releases.begin(), releases.end(), [&](const auto &image) {
            return image.platform == row.platform && image.version == row.version &&
                   image.sizeLabel == row.sizeLabel && image.edition == row.edition &&
                   image.url != row.url && stern::imageGameDirectory(image) == directory;
        });
        if (!replaced) images.push_back(row);
    }
    for (const auto &image : releases) {
        const auto existing = std::find_if(images.begin(), images.end(), [&](const auto &row) {
            return row.url == image.url && row.edition == image.edition;
        });
        if (existing == images.end()) images.push_back(image);
    }
    return images;
}

bool fetchSdCards(std::vector<stern::SdImage> *images, std::wstring *error,
                  const std::wstring &cacheDirectory) {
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
    if (!download_detail::readBody(request.value, maxPage, &html, error))
        return false;
    if (cacheDirectory.empty()) return parseSdCardsHtml(html, images, error);
    std::string fresh;
    if (!parsePage(html, images, error, &fresh)) return false;
    std::string merged;
    if (parsePage(fresh + readCache(cacheDirectory), images, nullptr, &merged))
        saveCache(cacheDirectory, merged);
    return true;
}

}  // namespace kiki::native::stern_manifest
