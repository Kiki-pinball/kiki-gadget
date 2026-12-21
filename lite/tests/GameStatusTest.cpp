#include "GameStatus.h"
#include "Staging.h"
#include <fstream>
#include <iostream>

using namespace kiki::lite;
using namespace kiki::lite::ui;

// Exercise the same action and explanation used by the Games pane even in
// Release builds, where assert() would otherwise be compiled out.
constexpr bool checkActions() {
    GameStatus state{true,true,true,true,false,false,VpxTable::NoneLinked};
    if (state.action() != RomAction::Run || state.hint() != strings::romOnlyHint) return false;
    state.table = VpxTable::Missing;
    if (state.action() != RomAction::Run || state.hint() != strings::missingTableHint) return false;
    state.table = VpxTable::Example;
    if (state.action() != RomAction::Run || state.hint() != strings::exampleHint) return false;
    state.table = VpxTable::Linked;
    if (state.action() != RomAction::Run || state.hint() != strings::playTip) return false;
    state.hasRom = false;
    if (state.action() != RomAction::Link || state.hint() != strings::findRom) return false;
    state.hasRom = true;
    state.gameSaved = false;
    if (state.action() != RomAction::Link || state.hint() != strings::linkAgain) return false;
    state.gameSaved = true;
    state.hasKiki = false;
    if (state.action() != RomAction::Setup || state.hint() != strings::needPlugin) return false;
    state.hasKiki = true;
    state.settingsSaved = false;
    if (state.action() != RomAction::Setup || state.hint() != strings::settingsWarning) return false;
    // File and setup failures must never strand an active player.
    state.hasRom = state.hasKiki = false;
    state.running = true;
    if (state.action() != RomAction::Stop || state.hint() != strings::runningHint) return false;
    state.stopping = true;
    return state.action() == RomAction::Stopping && state.hint() == strings::stoppingHint;
}
static_assert(checkActions());

#define CHECK(expr) do { if (!(expr)) { std::cerr << __LINE__ << ": " #expr "\n"; return 1; } } while (0)
int main() {
    Staging tmp;
    std::wstring error;
    CHECK(tmp.begin(fs::temp_directory_path(),error));
    Table game;
    CHECK(tableKind(game.vpx) == VpxTable::NoneLinked);
    game.vpx = tmp.path() / "My table.vpx";
    CHECK(tableKind(game.vpx) == VpxTable::Missing);
    CHECK(std::ofstream(game.vpx,std::ios::binary).write(
        reinterpret_cast<const char *>(starter::table),sizeof(starter::table)));
    CHECK(tableKind(game.vpx) == VpxTable::Example);
    // A replacement at the same path and size must lose the example label.
    CHECK(std::fstream(game.vpx,std::ios::binary|std::ios::in|std::ios::out).put(
        static_cast<char>(starter::table[0] ^ 1)));
    CHECK(tableKind(game.vpx) == VpxTable::Linked);
    game.rom = tmp.path() / "game.zip";
    CHECK(!romPresent(game));
    CHECK(std::ofstream(game.rom).put('x'));
    CHECK(romPresent(game));
    game.rom = tmp.path();
    CHECK(!romPresent(game));
    game.binary = "games/game";
    CHECK(!romPresent(game));
    CHECK(fs::create_directory(game.rom / "games"));
    CHECK(std::ofstream(game.rom / game.binary).put('x'));
    CHECK(romPresent(game));
#ifdef KIKI_LITE_PREPARED
    game.binary = "@prepared";
    CHECK(romPresent(game));
#endif
}
