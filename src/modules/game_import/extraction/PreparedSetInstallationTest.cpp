// Exercise the publication boundary with synthetic stored ZIPs. No game data,
// runtime, library cache or network access is needed.
#include "RomSetStage.h"
#include "../archive/rom_set/RomEdition.h"
#include "../archive/rom_set/VpmuLibraries.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <stdexcept>

namespace {
using namespace kiki::native;
namespace fs = std::filesystem;
namespace stage = rom_set_install::stage;

void require(bool value, const char *reason) {
    if (!value) throw std::runtime_error(reason);
}

void writeFixture(const std::wstring &path, bool includeLibraries) {
    std::wstring error;
    rom_set::Writer writer;
    require(writer.create(path, &error), "create staged set");
    for (const auto *name : rom_set::kMutableNamespaces)
        require(writer.addDirectory(std::string("root/") + name, 0755, 0, &error), "add namespace");
    const auto add = [&](const std::string &name) {
        require(writer.addFile(name, 1, 0755, 0, [](const auto &sink, std::wstring *) {
            const std::uint8_t stub = 1;
            return sink(&stub, 1);
        }, &error), "add synthetic member");
    };
    add("game");
    if (includeLibraries)
        for (const auto &lib : rom_set::vpmuLibraries) add(std::string("root/usr/lib/") + lib.name);
    require(writer.finish(&error), "finish staged set");
}

// Only the ELF header and interpreter are real structure. None of these
// executable bytes or checksums belong to a commercial release.
void writeGame(const std::wstring &path, bool indexed, bool missingBoot = false) {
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
    add("game", game + "modified");
    add("image.bin", "alternative artwork");
    if (indexed) {
        for (const auto *name : rom_set::kMutableNamespaces)
            require(writer.addDirectory(std::string("root/") + name, 0755, 0, &error), "add namespace");
        std::string index(56, '\0');
        index.replace(0, 4, "SIDX");
        index[4] = 48;
        index.replace(8, 11, "deadpool_le");
        index[40] = 1;
        index[41] = 16;
        index[43] = 2;
        add("root/games/spk/index/deadpool_le-1_16_0.sidx", index);
    } else {
        if (!missingBoot) add("boot/zImage", "kernel");
        add("root/lib/ld-linux.so.3", "loader");
        add("root/lib/libc.so.6", "libc");
        add("root/usr/local/spike/VERSION.txt", "SPIKE v2.7.0");
        for (const auto &lib : rom_set::vpmuLibraries)
            add(std::string("root/usr/lib/") + lib.name, "library");
    }
    require(writer.finish(&error), "finish ROM fixture");
}

void recognition(const fs::path &folder) {
    rom_set::SetName parsed;
    require(rom_set::recognizeSetPath(L"KKONG_103H_custom_music.ZIP", &parsed) &&
            parsed.gameDirectory == "king_kong_le" && parsed.version == "1.03.0", "new release");
    require(rom_set::recognizeSetPath(L"tmnt_159h.zip", &parsed) &&
            parsed.profileGame == "tmnt_le" && parsed.gameDirectory == "turtles_le", "alias");
    require(!rom_set::setNameForPath(L"stle_113h_mod.zip", &parsed) &&
            !rom_set::recognizeSetPath(L"stle_113h_.zip", &parsed) &&
            !rom_set::recognizeSetPath(L"stle_113hmod.zip", &parsed) &&
            !rom_set::recognizeSetPath(L"stle_113h.raw", &parsed), "ambiguous filename");
    std::wstring error;
    stage::VerificationDirectory output;
    require(output.reserve(folder, &error), "reserve import folder");
    for (const auto *name : {"stle_113h.zip", "stle_113h_mod.zip", "My Edition.zip",
                             "dpool_116h_music.zip", "broken.zip"}) {
        const std::string filename(name);
        const bool indexed = filename == "dpool_116h_music.zip";
        const bool manual = filename == "My Edition.zip";
        const bool broken = filename == "broken.zip";
        stage::TemporaryImage input{io::name(folder / name)};
        writeGame(input.path, indexed, broken);
        rom_set_install::Result game;
        const bool known = stage::identifySet(input.path, &game, &error);
        require(known == (!manual && !broken) && game.needsProfile == manual, "recognition");
        if (broken) continue;
        rom_set_install::AutomaticSupport support;
        if (manual) support.selectedSet = "stle_113h";
        require(rom_set_install::installPreparedSet(input.path, io::name(output.path), &game,
            &error, {}, {}, L"unused", &support), "install modified set");
        stage::TemporaryImage primary{game.setPath}, system{game.setPath + rom_set::vpmuSuffix};
        require(io::path(game.setPath).filename() == name, "preserve edition name");
        require(rom_set::isModifiedSet(game.setPath) == (filename != "stle_113h.zip"),
                "VPX selects suffixed and manually identified ZIPs explicitly");
        rom_set_install::Result reopened;
        require(stage::identifySet(game.setPath, &reopened, &error) && reopened.vpmu != indexed &&
                reopened.gameId == (indexed ? "deadpool_le" : "stranger_things_le") &&
                reopened.version == (indexed ? "1.16.0" : "1.13.0"), "reopen installed edition");
    }
}

enum class Case { CancelEarly, CancelPair, CancelPlain, MissingLibraries, BlockSystem, BlockMain, Complete };

void exercise(const fs::path &folder, Case scenario) {
    std::wstring error;
    rom_set_install::Result game;
    game.setName = "fixture";
    game.setPath = io::name(folder / "fixture.zip");
    game.vpmu = scenario != Case::CancelPlain;
    stage::TemporaryImage primary{game.setPath}, system{game.setPath + rom_set::vpmuSuffix};
    stage::TemporaryImage staged{io::name(folder / "set.kiki-verifying")};
    writeFixture(staged.path, scenario != Case::MissingLibraries);
    const auto projection = staged.path + rom_set::vpmuSuffix;
    const auto exists = [](const auto &path) { return fs::exists(io::path(path)); };
    bool reachedCommit = false, completed = false;
    const auto progress = [&](const extract::Progress &event) {
        if (event.percent == 98 && scenario == Case::CancelEarly) return false;
        if (event.percent == 99) {
            require(!reachedCommit && !exists(primary.path) && !exists(system.path),
                    "publication began before the last cancellation check");
            reachedCommit = true;
            require(exists(projection) == game.vpmu, "last check must follow companion creation");
            if (scenario == Case::CancelPair || scenario == Case::CancelPlain) return false;
            if (scenario == Case::BlockMain || scenario == Case::BlockSystem) {
                io::File marker;
                require(marker.create(scenario == Case::BlockMain ? primary.path : system.path) &&
                        marker.write("X", 1) && marker.flush(), "reserve a conflicting destination");
            }
        }
        if (event.percent == 100) {
            require(exists(primary.path) && exists(system.path), "incomplete pair at completion");
            completed = true;
            return false; // A late cancellation cannot undo publication.
        }
        return true;
    };
    stage::SetChecks checks;
    checks.full = false; // Synthetic members exercise structural checks only.
    const bool ok = stage::verifyAndPublish(staged.path, game, progress, &error, checks);
    const bool cancel = scenario == Case::CancelEarly || scenario == Case::CancelPair ||
                        scenario == Case::CancelPlain;
    require(ok == (scenario == Case::Complete) && completed == ok, "wrong completion state");
    require(reachedCommit == (scenario != Case::CancelEarly && scenario != Case::MissingLibraries),
            "wrong cancellation boundary");
    require(ok || !error.empty(), "missing failure reason");
    require((error.find(L"cancel") != std::wstring::npos) == cancel, "wrong cancellation status");
    require(!exists(projection) && !exists(projection + L".kiki-partial"), "leaked companion");
    require(exists(staged.path) == !ok, "incorrect ownership of the staged primary");
    require(exists(primary.path) == (ok || scenario == Case::BlockMain), "unexpected primary");
    require(exists(system.path) == (ok || scenario == Case::BlockSystem), "unexpected system");
    if (ok) {
        staged.path.clear();
        require(rom_set::verifyRomSet(primary.path, &error) && rom_set::verifyRomSet(system.path, &error),
                "published ZIPs failed verification");
    } else if (scenario == Case::BlockMain || scenario == Case::BlockSystem) {
        const auto file = io::path(scenario == Case::BlockMain ? primary.path : system.path);
        require(fs::file_size(file) == 1 && std::ifstream(file, std::ios::binary).get() == 'X',
                "replaced an existing destination");
    }
}
}  // namespace

int main() {
    try {
        stage::VerificationDirectory folder;
        std::wstring error;
        require(folder.reserve(fs::temp_directory_path(), &error, L".kiki-publish-test"), "reserve fixture folder");
        recognition(folder.path);
        for (auto scenario : {Case::CancelEarly, Case::CancelPair, Case::CancelPlain, Case::MissingLibraries,
                              Case::BlockSystem, Case::BlockMain, Case::Complete}) {
            exercise(folder.path, scenario);
            require(fs::is_empty(folder.path), "retry would inherit staging debris");
        }
        return 0;
    } catch (const std::exception &error) {
        std::fprintf(stderr, "FAIL: %s\n", error.what());
        return 1;
    }
}
