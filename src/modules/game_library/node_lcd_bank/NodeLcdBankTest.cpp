#include "NodeLcdBank.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace fs = std::filesystem;
namespace bank = kiki::native::node_lcd_bank;

// A custom bank must never fall through to installation or network access.
namespace kiki::native::artwork {
bool install(const fs::path &, const Pack &, const fs::path &, std::wstring *, const Progress &) {
    return false;
}
bool download(const fs::path &, const Pack &, std::wstring *, const Progress &, const std::wstring &) {
    return false;
}
}

#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "Failed at line %d: %s\n", __LINE__, #condition); return 1; \
} } while (false)

int main() {
    const auto root = fs::temp_directory_path() /
        (L"kiki-lcd-test-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    CHECK(fs::create_directory(root));
    struct Cleanup {
        fs::path directory;
        ~Cleanup() { std::error_code ec; fs::remove_all(directory, ec); }
    } cleanup{root};
    const auto data = root / "data";
    const auto table = root / "Batman.vpx";
    const auto ini = root / "Batman.ini";
    const auto images = root / "batman66-villain_tv";
    CHECK(fs::create_directory(images));
    const auto resolve = [&] { return bank::resolve(data, bank::batmanProfile, table); };

    // A valid P6 comment changes file length without changing the pixel count.
    // Share pixels in small groups to stay below the NTFS hard link limit.
    for (unsigned i = 0; i < 3325; ++i) {
        const auto path = images / (std::to_string(i) + ".ppm");
        if (i % 800 == 0) {
            std::ofstream frame(path, std::ios::binary);
            frame << "P6\n" << (i ? "" : "# custom\n") << "320 240\n255\n" << std::string(320 * 240 * 3, '\0');
            CHECK(frame.good());
        } else {
            fs::create_hard_link(images / (std::to_string(i - i % 800) + ".ppm"), path);
        }
    }
    const auto adjacent = resolve();
    CHECK(adjacent.path == images.wstring() && adjacent.action == bank::Action::InspectFull);
    CHECK(bank::batmanPack().files[0].bytes == 230415);
    CHECK(fs::file_size(images / "0.ppm") > bank::batmanPack().files[0].bytes);

    const std::string settings = "[Plugin.Kiki]\nNodeLcdBankPath = batman66-villain_tv\n";
    std::ofstream(ini, std::ios::binary) << settings;
    const auto manual = resolve();
    CHECK(manual.path == images.wstring() && manual.action == bank::Action::InspectFull);
    CHECK(!bank::resolve(data, bank::batmanProfile, table, false).error.empty());
    std::wstring ready, error;
    CHECK(bank::ensure(data, manual, {}, &ready, &error));
    CHECK(ready.empty() && !fs::exists(data / "assets"));
    CHECK(bank::configureTable(table, manual.path, &error));
    std::ifstream input(ini, std::ios::binary);
    CHECK(std::string(std::istreambuf_iterator<char>(input), {}) == settings);
    input.close();

    // An installed pack still has a fixed inventory, even with a receipt.
    const auto pack = kiki::native::artwork::root(data, bank::batmanPack());
    const auto managed = pack / images.filename();
    fs::create_directories(pack);
    fs::rename(images, managed);
    std::ofstream(pack / ".complete") << bank::batmanPack().revision << '\n';
    CHECK(resolve().action == bank::Action::Repair); // missing manual path
    fs::remove(ini);
    CHECK(resolve().path.empty());
    fs::rename(managed, images);

    // A partial folder remains selectable manually, but isn't auto-discovered.
    std::ofstream(ini, std::ios::binary) << settings;
    fs::remove(images / "1.ppm");
    const auto partial = resolve();
    CHECK(partial.path == images.wstring() && partial.action == bank::Action::Keep);
    fs::remove(ini);
    CHECK(resolve().path.empty());
    fs::create_directory(images / "1.ppm");
    CHECK(resolve().path.empty());
    return 0;
}
