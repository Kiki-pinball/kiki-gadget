#include "ZipCard.h"
#include "../../images/Image.h"
#include "../../filesystem/fat/Fat.h"
#include "../../extraction/RomSetInstallation.h"
#include <iostream>
#include <random>

using namespace kiki::native;

static_assert(zip::canStreamCard(zip::maxIndexedCardBytes + 1, true));
static_assert(!zip::canStreamCard(zip::maxIndexedCardBytes + 1, false));

int main(int argc, char **argv) {
    if (argc != 4) return 2;
    std::wstring error;
    const auto fail = [&] { std::wcerr << error << std::endl; return 1; };
    const auto path = wide(argv[1]);
    const std::string mode = argv[3];
    if (mode == "install" || mode == "install-table") {
        rom_set_install::Result result;
        const auto folder = wide(argv[2]);
        const auto table = mode == "install-table" ? folder : std::wstring{};
        if (!rom_set_install::installFromImage(path, folder, &result, &error,
                                               {}, nullptr, nullptr, {}, {}, table)) return fail();
        return 0;
    }
    zip::CardImage card;
    std::uint64_t last = 0;
    const bool opened = card.open(path, [&](auto done, auto total, const auto &) {
        if (done < last || done > total) std::abort();
        last = done;
        return mode != "cancel";
    }, &error);
    if (mode == "reject") return !opened && !error.empty() ? 0 : 1;
    if (mode == "cancel") return !opened && error.find(L"cancel") != error.npos ? 0 : 1;
    if (!opened) return fail();
    if (mode == "stored" && last != 0) return 1;
    if (mode == "indexed" && last != card.size()) return 1;
    io::File raw;
    if (!raw.open(wide(argv[2])) || raw.size() != card.size() || (last && last != raw.size())) return 1;
    std::vector<std::uint8_t> expected(193123), actual(expected.size());
    if (card.read(raw.size(), actual.data(), 1) || card.read(UINT64_MAX, actual.data(), 2)) return 1;
    const auto check = [&](std::uint64_t at) {
        const auto n = static_cast<size_t>(std::min<std::uint64_t>(expected.size(), raw.size() - at));
        return raw.read(at, expected.data(), n) && card.read(at, actual.data(), n, &error) &&
               std::equal(expected.begin(), expected.begin() + n, actual.begin());
    };
    for (auto pos = raw.size(); pos;) {
        pos -= std::min<std::uint64_t>(pos, expected.size());
        if (!check(pos)) return fail();
    }
    std::mt19937 rng(47);
    for (int i = 0; i < 32; ++i) if (!check(rng() % raw.size())) return fail();
    image::CardSource source(path);
    source.stream = &card;
    image::Inventory inventory;
    if (!image::inspectRawImage(source, &inventory, &error) || inventory.partitions.size() != 1 ||
        inventory.partitions.front().fileSystem != image::FileSystem::Fat) return fail();
    std::string kernel;
    std::uint64_t count = 0;
    if (!fat::streamRootFile(source, 512, 512 * 64, L"zImage", [&](const auto *p, size_t n) {
        kernel.append(reinterpret_cast<const char *>(p), n);
        return true;
    }, &count, &error) || kernel != "test") return fail();
    return 0;
}
