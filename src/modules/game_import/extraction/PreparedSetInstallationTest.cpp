// Exercise the publication boundary with synthetic stored ZIPs. No game data,
// runtime or network access is needed.
#include "RomSetStage.h"
#include "../package/SidxIdentity.h"
#include "../archive/rom_set/RomSet.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <algorithm>
#include <initializer_list>
#include <stdexcept>

namespace {
using namespace kiki::native;
namespace fs = std::filesystem;
namespace stage = rom_set_install::stage;

void require(bool value, const char *reason) {
    if (!value) throw std::runtime_error(reason);
}

// Only the ELF header and interpreter are real structure. None of these
// executable bytes or checksums belong to a commercial release.
void writeGame(const std::wstring &path, bool indexed, bool missingBoot = false,
               bool missingLoader = false, std::string index = "deadpool_le-1_16_0") {
    rom_set::Writer writer;
    std::wstring error;
    require(writer.create(path, &error), "create ROM fixture");
    const auto add = [&](const std::string &name, const std::string &data) {
        require(writer.addFile(name, data.size(), 0755, 0, [&](const auto &sink, std::wstring *) {
            return sink(reinterpret_cast<const std::uint8_t *>(data.data()), data.size());
        }, &error), "write ROM member");
    };
    std::string game(84, '\0');
    game.replace(0, 6, "\x7f" "ELF\x01\x01");
    game[18] = 40;
    game[28] = 52;
    game[42] = 32;
    game[44] = 1;
    game[52] = 3;
    game[56] = 84;
    const char interpreter[] = "/lib/ld-linux.so.3";
    game[68] = sizeof(interpreter);
    game.append(interpreter, sizeof(interpreter));
    // A renamed executable can provide its title without an index or a prompt.
    game.resize(360);
    game[32] = static_cast<char>(128);
    game[46] = 40;
    game[48] = 3;
    game[50] = 1;
    game[168 + 16] = static_cast<char>(248);
    game[168 + 20] = 9;
    game[208] = 1;
    game[208 + 16] = 4;
    game[208 + 17] = 1;
    game[208 + 20] = 96;
    game.replace(249, 7, ".rodata");
    const auto title = indexed ? index.substr(0, index.find('-')) : std::string("stranger_things_le");
    // Exercise both the very start of .rodata and a string after padding.
    game.replace(indexed ? 270 : 260, title.size(), title);
    add("game", game + "modified");
    add("image.bin", "alternative artwork");
    if (indexed) {
        for (const auto *name : rom_set::kMutableNamespaces)
            require(writer.addDirectory(std::string("root/") + name, 0755, 0, &error), "add namespace");
        // A modified full set can have stale index contents. The version in
        // the member name is enough to import it without reading any records.
        add("root/games/spk/index/" + index + ".sidx", "obsolete");
        add("root/mnt/boot/zImage", "kernel");
        if (!missingLoader) {
            add("root/lib/ld-real.so", "loader");
            require(writer.addSymlink("root/lib/ld-linux.so.3", "ld-real.so", 0777, 0, &error), "loader link");
        }
        add("root/usr/lib/libgstreamer-0.10.so.0", "unused");
        add("root/data/settings", "old settings");
    } else {
        if (!missingBoot) add("boot/zImage", "kernel");
        if (!missingLoader) add("root/lib/ld-linux.so.3", "loader");
    }
    add("root/lib/libc.so.6", "libc");
    require(writer.finish(&error), "finish ROM fixture");
}

void recognition(const fs::path &folder) {
    std::string directory;
    require(package::versionedIndexHint("beatles_diamond-1_29_0.sidx", &directory).valid &&
            directory == "beatles" &&
            package::versionedIndexHint("tmnt_le-1_59_0.sidx", &directory).valid &&
            directory == "turtles_le" &&
            package::versionedIndexHint("custom_game-1_00_0.sidx", &directory).valid &&
            directory == "custom_game", "use profile directories for index aliases");
    rom_set::SetName parsed;
    require(rom_set::spike2ProfileGame("turtles_le", "turtles_le") == "tmnt_le" &&
            rom_set::spike2ProfileGame("custom_title", "custom_le") == "custom_le",
            "use shared profile aliases and preserve unfamiliar installations");
    require(rom_set::recognizeSetPath(L"KING_KONG_LE-1.03.0_custom_music.ZIP", &parsed) &&
            parsed.gameDirectory == "king_kong_le" && parsed.version == "1.03.0", "new release");
    require(rom_set::recognizeSetPath(L"tmnt_le-1.59.0.zip", &parsed) &&
            parsed.profileGame == "tmnt_le" && parsed.gameDirectory == "turtles_le", "alias");
    require(!rom_set::setNameForPath(L"stranger_things_le-1.13.0_mod.zip", &parsed) &&
            !rom_set::recognizeSetPath(L"stle_113h.zip", &parsed) &&
            !rom_set::recognizeSetPath(L"tmnt_le-1.59.0.raw", &parsed), "opaque filename");
    std::string set;
    require(rom_set::installationName("batman", "batman", "1.14.0", &set) &&
            set == "batman_66-1.14.0", "profile-derived filename");
    require(rom_set::installationName("new_title", "New_Game", "2.01.0", &set) &&
            set == "new_game-2.01.0", "unlisted game");
    const auto &profiles = rom_set::spike2ProfileIds();
    require(std::find(profiles.begin(), profiles.end(), "TMNT_LE/1.59.0") != profiles.end(),
            "profile picker includes cabinet aliases");
    std::wstring error;
    stage::VerificationDirectory output;
    require(output.reserve(folder, &error), "reserve import folder");
    for (const auto *name : {"stle_113h.zip", "anything_113h_mod.zip", "My Edition.zip",
                             "bm66_112h.zip",
                             "dpool_116h_music.zip", "bm66_114h.zip", "batman-1.14.0_music.zip", "broken.zip"}) {
        const std::string filename(name);
        const bool edition = filename == "batman-1.14.0_music.zip";
        const bool alias = edition || filename == "bm66_114h.zip";
        const bool indexed = alias || filename == "dpool_116h_music.zip";
        const bool broken = filename == "broken.zip";
        stage::TemporaryImage input{io::name(folder / filename)};
        if (alias) writeGame(input.path, true, false, false, "batman-1_14_0");
        else writeGame(input.path, indexed, broken);
        rom_set_install::Result game;
        require(stage::identifySet(input.path, &game, &error) == !broken, "recognition");
        if (broken) continue;
        require(game.vpmu != indexed && !game.gameId.empty(), "identify game automatically");
        if (alias) require(game.gameId == "batman", "keep legacy installation ID");
        rom_set_install::SetNameResolver resolve;
        if (alias && !edition) resolve = [](const auto &id, auto *name, auto *) {
            return id.gameId == "batman_66" &&
                rom_set::installationName(id.gameDirectory, id.gameId, id.version, name);
        };
        require(rom_set_install::installPreparedSet(input.path, io::name(output.path), &game, &error,
                                                   {}, resolve), "install single ZIP");
        stage::TemporaryImage primary{game.setPath};
        const auto expected = edition ? "batman_66-1.14.0_music.zip" : alias ? "batman_66-1.14.0.zip" :
                              indexed ? "deadpool_le-1.16.0.zip" : filename;
        require(game.vpmu && io::path(game.setPath).filename() == expected, "edition name");
        if (filename == "bm66_112h.zip")
            require(game.gameId == "stranger_things_le" && game.version == "1.12.0",
                    "the short prefix cannot override the game inside");
        require(std::distance(fs::directory_iterator(output.path), fs::directory_iterator{}) == 1,
                "only the game ZIP was published");
        rom_set_install::Result reopened;
        require(stage::identifySet(game.setPath, &reopened, &error) && reopened.vpmu &&
                reopened.gameId == game.gameId &&
                reopened.gameId == (alias ? "batman_66" : indexed ? "deadpool_le" : "stranger_things_le") &&
                reopened.version == game.version, "reopen installed edition");
        std::vector<rom_set::MemberInfo> files;
        require(rom_set::listRomSet(game.setPath, &files, &error), "inspect installed set");
        require(files.size() == 5 && std::all_of(files.begin(),files.end(),[](const auto &f) {
            return !f.symlink && (f.name == "game" || f.name == "image.bin" ||
                f.name == "boot/zImage" || f.name == "root/lib/ld-linux.so.3" ||
                f.name == "root/lib/libc.so.6");
        }), "compact members and resolved library links");
        require(rom_set::verifyRomSet(game.setPath, &error), "valid published ZIP");
        require(rom_set_install::installPreparedSet(input.path, io::name(folder), &reopened, &error) &&
                reopened.setPath == input.path && reopened.vpmu != indexed, "keep installed sets in place");
        if (alias) require(reopened.gameId == "batman", "kept the original save identity");
    }
}

void tableLayout(const fs::path &folder) {
    std::wstring error;
    const auto images = folder / "kiki/images";
    const auto roms = folder / "pinmame/roms";
    fs::create_directories(images);
    stage::TemporaryImage input{io::name(folder / "dpool_116h.zip")};
    writeGame(input.path, true, false);
    rom_set_install::Result game;
    const auto install = [&](const std::wstring &source) {
        return rom_set_install::installPreparedSet(source, io::name(images), &game, &error,
                                                  {}, {}, io::name(folder));
    };
    require(install(input.path), "install SPIKE 2 in a table folder");
    const auto zip = game.setPath;
    require(io::path(zip) == roms / "deadpool_le-1.16.0.zip" && fs::is_empty(images),
            "publish one compact set beside the table");
    require(install(zip) && game.setPath == zip, "reuse an existing PinMAME set");
    const auto old = images / "old.zip";
    fs::rename(io::path(zip), old);
    require(install(io::name(old)) && game.setPath == io::name(old), "reuse existing Kiki set");
    fs::remove(old);
    fs::remove(roms);
    fs::remove(roms.parent_path());
    fs::remove(images);
    fs::remove(images.parent_path());
}

void publication(const fs::path &folder, bool indexed) {
    std::wstring error;
    stage::VerificationDirectory output;
    require(output.reserve(folder, &error), "reserve import folder");
    stage::TemporaryImage input{io::name(folder / "dpool_116h.zip")};
    rom_set_install::Result game;
    {
        stage::TemporaryImage incomplete{io::name(folder / "dpool_116h_custom.zip")};
        writeGame(incomplete.path, indexed, false, true);
        require(!rom_set_install::installPreparedSet(incomplete.path, io::name(output.path), &game, &error) &&
                fs::is_empty(output.path), "published a set without its loader");
    }
    writeGame(input.path, indexed);
    require(!rom_set_install::installPreparedSet(input.path, io::name(output.path), &game, &error,
                [](const auto &event) { return event.percent == 0; }) && fs::is_empty(output.path),
            "cancelled publication left files behind");
    stage::TemporaryImage primary{io::name(output.path /
        (indexed ? "deadpool_le-1.16.0.zip" : "dpool_116h.zip"))};
    {
        io::File marker;
        require(marker.create(primary.path) && marker.write("X", 1) && marker.flush(), "occupy destination");
    }
    require(!rom_set_install::installPreparedSet(input.path, io::name(output.path), &game, &error) &&
            fs::file_size(io::path(primary.path)) == 1 &&
            std::ifstream(io::path(primary.path), std::ios::binary).get() == 'X',
            "existing destination modified");
}
}  // namespace

int main() {
    try {
        stage::VerificationDirectory folder;
        std::wstring error;
        require(folder.reserve(fs::temp_directory_path(), &error, L".kiki-publish-test"), "reserve fixture folder");
        recognition(folder.path);
        tableLayout(folder.path);
        publication(folder.path, true);
        publication(folder.path, false);
        require(fs::is_empty(folder.path), "retry would inherit staging debris");
        return 0;
    } catch (const std::exception &error) {
        std::fprintf(stderr, "FAIL: %s\n", error.what());
        return 1;
    }
}
