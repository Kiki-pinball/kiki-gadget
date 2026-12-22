// Synthetic PNG/ROM-set coverage; no game data or network access is used.
#include "FirmwareArtworkProvider.h"
#include "PlayfieldBundleLayouts.h"

#include "core/Json.h"
#include "modules/game_import/archive/rom_set/RomSet.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace {

namespace fs = std::filesystem;
namespace pb = kiki::native::playfield_bundles;
namespace json = kiki::native::json;
using kiki::native::rom_set::Writer;

constexpr char kMember[] =
    "assets/nuk/images/TestMode/Rodeo_LE_Service_Playfield_Wireframe_300dpi_cropped.png";
constexpr char kFirmware[] =
    "artwork/firmware:assets/nuk/images/TestMode/Rodeo_LE_Service_Playfield_Wireframe_300dpi_cropped.png";
constexpr char kProMember[] =
    "assets/nuk/images/TestMode/Rodeo_PRO_Service_Playfield_Wireframe_300dpi_cropped.png";

void require(bool condition, const char *message) {
    if (!condition) throw std::runtime_error(message);
}

struct Fixture {
    Fixture() {
        const auto stamp = std::chrono::high_resolution_clock::now()
            .time_since_epoch().count();
        root = fs::temp_directory_path() /
               ("kiki-firmware-artwork-" + std::to_string(stamp));
        require(fs::create_directories(root), "create test directory");
    }
    ~Fixture() { std::error_code ignored; fs::remove_all(root, ignored); }
    fs::path root;
};

std::string png() {
    const std::string header("\x89PNG\r\n\x1a\n\0\0\0\rIHDR\0\0\1\x38\0\0\2\xc6", 24);
    return header + "pixels";
}

void writeFile(const fs::path &path, const std::string &bytes) {
    fs::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    require(static_cast<bool>(output.write(bytes.data(), bytes.size())),
            "write extracted fixture");
}

void writeSet(const fs::path &path, const std::string &artwork) {
    std::wstring error;
    Writer writer;
    require(writer.create(path.wstring(), &error), "create ROM set");
    const std::uint8_t game = 1;
    require(writer.addFile("game", 1, 0755, 0,
        [&](const kiki::native::rom_set::ByteSink &sink, std::wstring *) {
            return sink(&game, 1);
        }, &error), "add game");
    require(writer.addFile(kMember, artwork.size(), 0644, 0,
        [&](const kiki::native::rom_set::ByteSink &sink, std::wstring *) {
            return sink(reinterpret_cast<const std::uint8_t *>(artwork.data()),
                        artwork.size());
        }, &error), "add playfield");
    require(writer.finish(&error), "finish ROM set");
}

struct Files : pb::Provider {
    std::vector<std::string> models() const override { return {"KING_KONG_LE"}; }
    bool read(const std::string &, const std::string &relative,
              std::string *out) const override {
        if (relative == "source.json") {
            *out = std::string("{\"device_keys\":\"manual\",\"platform\":\"spike2\",\"profile_id\":\"KING_KONG_LE/1.03.0\",\"artwork\":{\"") +
                   kMember + "\":\"firmware:" + kMember + "\"}}";
        } else if (relative == "layout.json") {
            *out = std::string("{\"overlays\":[{\"image\":\"") + kMember +
                   "\",\"devices\":{\"lamps\":{\"11\":[0.1859,0.6282]}}}]}";
        } else if (relative == "inventory.json") {
            *out = R"({"lamps":[{"id":"11","address":"8-LP-24","name":"CLIFFHANGER","slot":8,"index":24,"kind":"FEATURE"}]})";
        } else {
            return false;
        }
        return true;
    }
};

std::unique_ptr<pb::FirmwareArtworkProvider> provider(const fs::path &game) {
    return std::make_unique<pb::FirmwareArtworkProvider>(
        std::make_unique<Files>(), game.wstring());
}

void checkRealRomSet(const fs::path &game, const fs::path &defaults) {
    pb::FirmwareArtworkProvider selected(
        std::make_unique<pb::DirectoryProvider>(defaults.wstring()),
        game.wstring());
    pb::Store store(&selected, L"");
    for (const auto &[model, member] : {
            std::pair{"KING_KONG_LE", kMember},
            std::pair{"KING_KONG_PRO", kProMember}}) {
        std::vector<std::uint8_t> expected;
        std::uint64_t expectedBytes = 0;
        require(kiki::native::rom_set::readRomSetMember(
                    game.wstring(), member, 8 * 1024 * 1024, &expected,
                    &expectedBytes, nullptr) && expectedBytes == expected.size(),
                "read real ROM-set artwork");
        const auto actual = store.artworkBytes(model, 0);
        require(actual && actual->size() == expected.size() &&
                std::equal(actual->begin(), actual->end(),
                           reinterpret_cast<const char *>(expected.data())),
                "bundle returns exact real-ROM PNG");
        kiki::game_library::playfield::Layout layout;
        std::wstring profile, error;
        const std::wstring id = std::wstring(
            model, model + std::char_traits<char>::length(model)) + L"/1.03.0";
        require(pb::loadLayoutForProfile(selected, id, &layout, &profile,
                                         &error) &&
                profile == id && !layout.lamps.empty() &&
                !layout.switches.empty() && !layout.drivers.empty(),
                "load real 1.03.0 service layout");
    }
    std::puts("Real King Kong 1.03.0 LE/Pro ROM-set layouts and artwork: ok");
}

}  // namespace

int main(int argc, char **argv) {
    try {
        Fixture fixture;
        const auto first = fixture.root / "first.zip";
        const auto second = fixture.root / "second.zip";
        writeSet(first, png());
        writeSet(second, png() + "-new");

        std::vector<std::uint8_t> direct;
        std::uint64_t directBytes = 0;
        std::wstring directError;
        require(kiki::native::rom_set::readRomSetMember(
                    first.wstring(), kMember, 1024, &direct, &directBytes,
                    &directError),
                "direct ROM-set member read");
        require(directBytes == png().size() &&
                std::string(reinterpret_cast<const char *>(direct.data()),
                            direct.size()) == png(), "direct ROM-set bytes");

        auto selected = provider(first);
        std::string provided;
        require(selected->read("KING_KONG_LE", kFirmware, &provided) &&
                provided == png(), "direct provider read");
        for (const auto &[profile, model] : {
                std::pair{L"FOO_FIGHTERS_LE/1.06.0", "FOO_FIGHTERS_LE"},
                std::pair{L"FOO_FIGHTERS_PRO/1.06.0", "FOO_FIGHTERS_PRO"},
                std::pair{L"KING_KONG_LE/1.03.0", "KING_KONG_LE"},
                std::pair{L"KING_KONG_PRO/1.03.0", "KING_KONG_PRO"}})
            require(pb::modelForProfile(profile) == model,
                    "new profile maps to its shared model");
        kiki::game_library::playfield::Layout layout;
        std::wstring profile, layoutError;
        std::string platform;
        require(pb::loadLayoutForProfile(*selected, L"KING_KONG_LE/1.03.0",
                                         &layout, &profile, &layoutError,
                                         &platform) &&
                profile == L"KING_KONG_LE/1.03.0" && platform == "spike2" &&
                layout.lamps.size() == 1 &&
                layout.lamps.begin()->first == L"11",
                "load exact-version firmware layout");
        pb::Store store(selected.get(), L"");
        const auto artwork = store.artworkBytes("KING_KONG_LE", 0);
        require(artwork && *artwork == png(), "read playfield from ROM set");

        const auto bundle = store.bundleJson("KING_KONG_LE");
        json::Value document;
        require(bundle && json::parse(*bundle, &document), "read bundle payload");
        const auto *overlays = document.find("overlays");
        require(overlays && overlays->isArray() && overlays->array().size() == 1,
                "one playfield overlay");
        const auto *available = overlays->array()[0].find("artwork");
        const auto *width = overlays->array()[0].find("width");
        const auto *height = overlays->array()[0].find("height");
        require(available && available->boolean() && width &&
                width->numberToken() == "312" && height &&
                height->numberToken() == "710", "artwork probe and dimensions");
        const auto *inventory = document.find("inventory");
        const auto *lamps = inventory ? inventory->find("lamps") : nullptr;
        require(lamps && lamps->isArray() && lamps->array().size() == 1,
                "manual inventory");
        const auto &lamp = lamps->array()[0];
        const auto *id = lamp.find("id");
        const auto *manual = lamp.find("manual");
        const auto *address = lamp.find("address");
        require(id && id->string() == "11" && manual &&
                manual->string() == "11" && address &&
                address->string() == "8-LP-24", "retain manual-id layout keys");

        selected->setGamePath(second.wstring());
        const auto updated = store.artworkBytes("KING_KONG_LE", 0);
        require(updated && *updated == png() + "-new", "follow selected ROM set");

        const auto extracted = fixture.root / "extracted";
        writeFile(extracted / "game", "game");
        writeFile(extracted / kMember, png() + "-disk");
        selected->setGamePath((extracted / "game").wstring());
        const auto disk = store.artworkBytes("KING_KONG_LE", 0);
        require(disk && *disk == png() + "-disk", "read extracted game artwork");
        const auto diskBundle = store.bundleJson("KING_KONG_LE");
        json::Value diskDocument;
        require(diskBundle && json::parse(*diskBundle, &diskDocument),
                "read extracted bundle payload");
        const auto *diskOverlays = diskDocument.find("overlays");
        const auto *diskAvailable = diskOverlays && diskOverlays->isArray() &&
                !diskOverlays->array().empty()
            ? diskOverlays->array()[0].find("artwork") : nullptr;
        require(diskAvailable && diskAvailable->boolean(),
                "probe extracted artwork header");

        std::string rejected;
        require(!selected->read("KING_KONG_LE",
                "artwork/firmware:assets/nuk/images/../secret.png", &rejected),
                "reject parent traversal");
        require(!selected->read("KING_KONG_LE",
                "artwork/firmware:assets/nuk/images/TestMode/image.jpg", &rejected),
                "restrict firmware artwork to PNG");
        require(!selected->read("KING_KONG_LE",
                "artwork/firmware:/etc/passwd", &rejected),
                "restrict firmware artwork to the image root");
        selected->setGamePath({});
        require(!store.artworkBytes("KING_KONG_LE", 0),
                "no implicit game selection");
        require(argc == 1 || argc == 3,
                "optional real check: <rom-set.zip> <playfield_defaults>");
        if (argc == 3) checkRealRomSet(argv[1], argv[2]);
        std::puts("Firmware artwork provider and manual bundle mapping: ok");
        return 0;
    } catch (const std::exception &error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
