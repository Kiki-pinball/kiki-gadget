#pragma once
#include "TableIntegration.h"
#include <filesystem>

namespace kiki::native::pinmame_roms {
// VPX 10.8.1's table-local PinMAME alias is one mapping, not a chain.
// Empty means an invalid requested name or an invalid matching alias target.
std::string resolvedName(const std::filesystem::path &table, const std::string &rom);
std::filesystem::path requiredArchive(const std::filesystem::path &table, const std::string &rom);
std::filesystem::path destination(const std::filesystem::path &table, const std::string &rom);
bool available(const std::filesystem::path &table, const table_script::PinMameRom &rom);
// Presentation may reuse a successful ZIP inspection until file identity,
// length or timestamps change. Launch and install use the uncached checks.
bool availableCached(const std::filesystem::path &table, const table_script::PinMameRom &rom);
// Installs the downloaded ROM beside the table without unpacking ROM contents
// or replacing existing files. The download decides what is placed: the file
// itself when its name is a ROM set name, else every ROM-named .zip member of
// a bundle, each under its own name. The finder's required set is only a
// search guess; whether a set works is VPX's decision at launch. `installed`
// receives the set names actually placed.
bool install(const std::filesystem::path &download, const std::wstring &serverName,
             const std::filesystem::path &table, std::vector<std::string> *installed,
             std::wstring *error);
} // namespace kiki::native::pinmame_roms
