#include "SternGameCodeData.h"

#include <cstdio>
#include <cstring>
#include <cwchar>

#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #condition); return 1; \
} } while (0)

namespace {
struct Expected {
    const wchar_t *profile, *version, *url;
    std::uint64_t bytes;
    const char *sha1;
    unsigned editions;
};

unsigned editionBit(const wchar_t *edition) {
    if (std::wcscmp(edition, L"Pro") == 0) return 1;
    if (std::wcscmp(edition, L"Pre") == 0) return 2;
    if (std::wcscmp(edition, L"LE") == 0) return 4;
    return 0;
}
}

int main() {
    static const Expected expected[] = {
        {L"FOO_FIGHTERS_PRO/1.06.0", L"1.06.0",
         L"https://f002.backblazeb2.com/file/gamecode/foo_fighters_121_1.06.0_1797367547893575590/foo_fighters_pro-1_06_0_spike2.Release.16G.sdcard.raw.zip",
         5002471748ULL, "8132c9ad93e480b84874d910228669c910d88248", 1},
        {L"FOO_FIGHTERS_LE/1.06.0", L"1.06.0",
         L"https://f002.backblazeb2.com/file/gamecode/foo_fighters_121_1.06.0_1797367547893575590/foo_fighters_le-1_06_0_spike2.Release.16G.sdcard.raw.zip",
         5002712886ULL, "f1c789954aeb621e54302dbae3f5596fb11911ed", 6},
        {L"KING_KONG_PRO/1.03.0", L"1.03.0",
         L"https://f002.backblazeb2.com/file/gamecode/king_kong_180_1.03.0_1797553817473949535/king_kong_pro-1_03_0_spike2.Release.16G.sdcard.raw.zip",
         3933323922ULL, "70ef16c46a03ece23a816c086dca4fce4fdd1ef0", 1},
        {L"KING_KONG_LE/1.03.0", L"1.03.0",
         L"https://f002.backblazeb2.com/file/gamecode/king_kong_180_1.03.0_1797553817473949535/king_kong_le-1_03_0_spike2.Release.16G.sdcard.raw.zip",
         3933185916ULL, "d4ca6e1740610b5cd63d7516d562b416110b3970", 6},
    };
    CHECK(std::wcscmp(kiki::native::stern::data::kCapturedUtc, L"2026-12-22") == 0);
    for (const auto &wanted : expected) {
        unsigned found = 0;
        for (std::size_t i = 0; i < kiki::native::stern::data::kSdImageRowCount; ++i) {
        const auto &row = kiki::native::stern::data::kSdImageRows[i];
            if (std::wcscmp(row.profileId, wanted.profile) != 0 ||
                std::wcscmp(row.version, wanted.version) != 0 ||
                std::wcscmp(row.url, wanted.url) != 0)
                continue;
            CHECK(row.bytes == wanted.bytes);
            CHECK(std::strcmp(row.sha1Hex, wanted.sha1) == 0);
            CHECK(std::wcscmp(row.sizeLabel, L"16G") == 0);
            CHECK(!row.secure);
            CHECK(std::wcscmp(row.driveFileId, L"") == 0);
            found |= editionBit(row.edition);
        }
        CHECK(found == wanted.editions);
    }
    unsigned older = 0;
    for (std::size_t i = 0; i < kiki::native::stern::data::kSdImageRowCount; ++i) {
        const auto &row = kiki::native::stern::data::kSdImageRows[i];
        if (std::wcscmp(row.version, L"0.97.0") == 0 &&
            std::wcscmp(row.gameId, L"king_kong_le") == 0) older |= 2;
        if (std::wcscmp(row.version, L"1.04.0") == 0 &&
            std::wcscmp(row.gameId, L"foo_fighters_le") == 0) older |= 4;
    }
    CHECK(older == 6);
    std::puts("Stern catalog four-version metadata and older-release preservation: ok");
    return 0;
}
