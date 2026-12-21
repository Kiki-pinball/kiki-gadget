#pragma once
#include <filesystem>
#include "../host/SystemSession.h"
#include <string>
#include <string_view>
#include <vector>
namespace kiki::native::systems {
struct InstalledGame { std::filesystem::path game, manifest, state; };
// Read-only availability check. Launch preparation authenticates the code and
// dependency bytes; callers never infer a game's storage from a table name.
bool readRegisteredGame(const std::filesystem::path &dataRoot, InstalledGame *game);
bool hasTableInstallation(const std::filesystem::path &table);
struct GameReadiness {
    bool recognized = false, game = false, table = false;
    std::wstring profile, gameRoot, error;
};
// Game readiness is independent of VPX and its companion-file layout.
GameReadiness gameReadiness(const std::filesystem::path &table);
bool prepareRegisteredLaunch(const std::filesystem::path &store,
    const std::filesystem::path &run, SystemLaunch *launch, std::wstring *error);
bool tableInstallationReady(const std::filesystem::path &table);
// File binding only; the caller supplies a launch record from prepareLaunch.
// Retains backups and preserves all unrelated table INI content.
bool configureTableFiles(const std::filesystem::path &table, const std::string &record,
                         std::wstring *error, bool sharedIni = false,
                         const std::string &initialSettings = {});
bool setupRegisteredTable(const std::filesystem::path &store,
                          const std::filesystem::path &table, std::wstring *error);
// Match by registered profile or an existing table binding. Never inspect
// the contents of another game's tables.
bool matchesRegisteredGame(std::wstring_view profileId,
    const std::vector<std::filesystem::path> &gameTables);
// Prepare a selected VPX from the game-level registration before committing a
// new table choice. Runs only for the registered game; every other game is
// accepted without reading its table. No previous filename/sidecar is required.
bool prepareRegisteredTableSelection(const std::filesystem::path &dataRoot,
    const std::filesystem::path &table, bool registeredGame, std::wstring *error);
}
