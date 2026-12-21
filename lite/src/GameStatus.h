#pragma once

#include "Strings.h"
#include "Workflow.h"
#include "Starter.h"
#include "platform/ImportFile.h"
#include <algorithm>
#include <array>

namespace kiki::lite::ui {
enum class RomAction { Run, Stop, Stopping, Setup, Link };
enum class VpxTable { NoneLinked, Missing, Example, Linked };

inline bool romPresent(const Table &game) {
    std::error_code ec;
    if (game.binary.empty()) return fs::is_regular_file(game.rom,ec);
#ifdef KIKI_LITE_PREPARED
    // Prepared installations use a registration marker instead of a binary path.
    if (game.binary == "@prepared") return fs::is_directory(game.rom,ec);
#endif
    return fs::is_regular_file(game.rom / native::io::path(native::wide(game.binary)),ec);
}

inline VpxTable tableKind(const fs::path &path) {
    if (path.empty()) return VpxTable::NoneLinked;
    std::error_code ec;
    if (!fs::is_regular_file(path,ec)) return VpxTable::Missing;
    // The generated example is renamed to the game title. A replacement
    // table can have the exact same name, so compare only starter-sized files.
    if (fs::file_size(path,ec) == sizeof(starter::table)) {
        native::io::File file;
        std::array<unsigned char,sizeof(starter::table)> bytes;
        if (file.open(native::io::name(path)) && file.read(0,bytes.data(),bytes.size()) &&
            std::ranges::equal(bytes,starter::table)) return VpxTable::Example;
    }
    return VpxTable::Linked;
}

struct GameStatus {
    bool settingsSaved, gameSaved, hasKiki, hasRom, running, stopping;
    VpxTable table;

    // The player loads the saved setup and game in a separate process.
    // A table is optional, and a running player must always be stoppable.
    constexpr RomAction action() const {
        if (running) return stopping ? RomAction::Stopping : RomAction::Stop;
        if (!settingsSaved || !hasKiki) return RomAction::Setup;
        if (!gameSaved || !hasRom) return RomAction::Link;
        return RomAction::Run;
    }

    constexpr const char *hint() const {
        if (running) return stopping ? strings::stoppingHint : strings::runningHint;
        if (!settingsSaved) return strings::settingsWarning;
        if (!hasKiki) return strings::needPlugin;
        if (!gameSaved) return strings::linkAgain;
        if (!hasRom) return strings::findRom;
        switch (table) {
        case VpxTable::NoneLinked: return strings::romOnlyHint;
        case VpxTable::Missing: return strings::missingTableHint;
        case VpxTable::Example: return strings::exampleHint;
        case VpxTable::Linked: return strings::playTip;
        }
        return "";
    }
};
} // namespace kiki::lite::ui
