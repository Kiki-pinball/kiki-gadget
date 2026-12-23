#include "SternManifest.h"
#include "SternDownloadPlan.h"

#include <filesystem>
#include <algorithm>
#include "modules/updates/download/WindowsHttpRequest.h"

#include <cstdio>
#include <cstring>

#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #condition); return 1; \
} } while (0)

namespace kiki::native {
std::wstring wide(const std::string &text) {
    return std::wstring(text.begin(), text.end());
}
}

namespace kiki::native::download_detail {
std::string responseBody;

bool exchange(const std::wstring &, const HttpExchange &, InternetHandle *,
              InternetHandle *, InternetHandle *, HttpResponse *, std::wstring *) {
    return !responseBody.empty();
}

bool readBody(HINTERNET, std::uint64_t, std::string *data, std::wstring *) {
    *data = responseBody;
    return true;
}
}

int main() {
    const std::string html = R"(
<a data-url="https://f002.backblazeb2.com/file/gamecode/king_kong_180_1.03.0_1797553817473949535/king_kong_pro-1_03_0_spike2.Release.16G.sdcard.raw.zip">King Kong: Myth of Terror Island Pro - v1.03.0</a>
<a data-url="https://f002.backblazeb2.com/file/gamecode/king_kong_180_1.03.0_1797553817473949535/king_kong_le-1_03_0_spike2.Release.16G.sdcard.raw.zip">King Kong: Myth of Terror Island Premium - v1.03.0</a>
<a data-url="https://f002.backblazeb2.com/file/gamecode/king_kong_180_1.03.0_1797553817473949535/king_kong_le-1_03_0_spike2.Release.16G.sdcard.raw.zip">King Kong: Myth of Terror Island LE - v1.03.0</a>
<a data-url="https://f002.backblazeb2.com/file/gamecode/foo_fighters_121_1.06.0_1797367547893575590/foo_fighters_pro-1_06_0_spike2.Release.16G.sdcard.raw.zip">Foo Fighters Pro - v1.06.0</a>
<a data-url="https://f002.backblazeb2.com/file/gamecode/foo_fighters_121_1.06.0_1797367547893575590/foo_fighters_le-1_06_0_spike2.Release.16G.sdcard.raw.zip">Foo Fighters Premium - v1.06.0</a>
)";
    std::vector<kiki::native::stern::SdImage> images;
    std::wstring error;
    CHECK(kiki::native::stern_manifest::parseSdCardsHtml(html, &images, &error));
    CHECK(images.size() == 5);
    CHECK(std::wcscmp(images[0].edition.c_str(), L"Pro") == 0);
    CHECK(std::wcscmp(images[1].edition.c_str(), L"Pre") == 0);
    CHECK(std::wcscmp(images[2].edition.c_str(), L"LE") == 0);
    CHECK(std::wcscmp(images[3].edition.c_str(), L"Pro") == 0);
    CHECK(std::wcscmp(images[4].edition.c_str(), L"Pre") == 0);
    CHECK(std::wcscmp(images[0].gameId.c_str(), L"king_kong_pro") == 0);
    CHECK(std::wcscmp(images[1].gameId.c_str(), L"king_kong_le") == 0);
    CHECK(std::wcscmp(images[2].gameId.c_str(), L"king_kong_le") == 0);
    CHECK(std::wcscmp(images[1].url.c_str(), images[2].url.c_str()) == 0);
    CHECK(std::wcscmp(images[3].version.c_str(), L"1.06.0") == 0);
    CHECK(std::wcscmp(images[1].version.c_str(), L"1.03.0") == 0);
    using namespace kiki::native;
    using namespace stern_download;
    const auto cache = std::filesystem::temp_directory_path() /
        ("kiki-stern-test-" + std::to_string(GetCurrentProcessId()));
    CHECK(std::filesystem::create_directory(cache));
    auto &response = download_detail::responseBody;
    response = html;
    CHECK(stern_manifest::fetchSdCards(&images, &error, cache.wstring()));
    CHECK(stern_manifest::cachedSdCards(cache.wstring()).size() == 5);
    response = R"(<a data-url="https://f002.backblazeb2.com/file/gamecode/metallica_spike-1_05_0.Release.32G.sdcard.raw.zip">Metallica Remastered LE - v1.05.0</a>)";
    CHECK(stern_manifest::fetchSdCards(&images, &error, cache.wstring()));
    CHECK(images.size() == 6);
    response.insert(response.find("metallica_spike"), "reissue/");
    CHECK(stern_manifest::fetchSdCards(&images, &error, cache.wstring()));
    CHECK(images.size() == 6 && images.front().url.find(L"reissue/") != std::wstring::npos);
    response = "<html>Service unavailable</html>";
    CHECK(!stern_manifest::fetchSdCards(&images, &error, cache.wstring()));
    response.clear();
    CHECK(!stern_manifest::fetchSdCards(&images, &error, cache.wstring()));
    images = stern_manifest::cachedSdCards(cache.wstring());
    CHECK(images.size() == 6);
    std::filesystem::remove_all(cache);

    const auto catalog = stern_manifest::publisherImages(images);
    const rom_launch::ProfileInventory profiles{
        {L"METALLICA_REMASTERED_LE/1.05.0", L"1.05.0", L"metallica_spike", L"spike2"},
        {L"KING_KONG_LE/1.03.0", L"1.03.0", L"king_kong_le", L"spike2"},
        {L"KING_KONG_PRO/1.03.0", L"1.03.0", L"king_kong_pro", L"other-platform"}};
    const auto choices = planDownloadChoices(catalog, profiles);
    CHECK(filterChoices(choices, {}).size() == choices.size());
    const auto metallica = matchingChoices(choices, L"metallica remastered");
    CHECK(std::any_of(metallica.begin(), metallica.end(), [](const auto &row) {
        return row.image->version == L"1.05.0" && row.supported() &&
               row.runtimeProfileId == L"METALLICA_REMASTERED_LE/1.05.0";
    }));
    const auto fresh = planDownloadChoices(images, profiles);
    CHECK(fresh.size() == 5);
    const auto le = filterChoices(fresh, {L"king kong", EditionFilter::PremiumLE});
    CHECK(le.size() == 1 && le.front().editions.size() == 2 && le.front().supported());
    const auto pro = filterChoices(fresh, {L"king kong", EditionFilter::Pro});
    CHECK(pro.size() == 1 && pro.front().support == Support::NoProfile);
    CHECK(rowBadges(pro.front(), {}).front().tone == BadgeTone::Neutral);
    CHECK(!rowNotice(pro.front(), planTransfer(*pro.front().image, false), {}, {}).warning);
    for (const auto &row : planDownloadChoices(images, {}))
        CHECK(row.support == Support::Unknown);
    auto versions = std::vector<stern::SdImage>{images.front(), images.front()};
    versions.back().version = L"1.06.0";
    versions.back().url = L"https://example.invalid/metallica_spike-1_06_0.zip";
    const auto both = planDownloadChoices(versions, profiles);
    CHECK(both.size() == 2 && both[0].support == Support::NoProfile && both[1].supported());
    auto ambiguous = profiles;
    ambiguous.push_back({L"OTHER/1.05.0", L"1.05.0", L"metallica_spike", L"spike2"});
    CHECK(!planDownloadChoices(versions, ambiguous)[1].supported());
    std::puts("Stern releases, offline refresh, profile aliases and filters: ok");
    return 0;
}
