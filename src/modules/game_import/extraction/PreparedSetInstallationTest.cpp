// Exercise the publication boundary with synthetic stored ZIPs. No game data,
// runtime, library cache or network access is needed.
#include "RomSetStage.h"
#include "../archive/rom_set/RomSet.h"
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
