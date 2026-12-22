#include "SternManifest.h"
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
bool exchange(const std::wstring &, const HttpExchange &, InternetHandle *,
              InternetHandle *, InternetHandle *, HttpResponse *, std::wstring *) {
    return false;
}

bool readBody(HINTERNET, std::uint64_t, std::string *, std::wstring *) {
    return false;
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
    std::puts("Stern manifest Pro/Premium/LE edition parsing: ok");
    return 0;
}
