#pragma once
#include <filesystem>
#include <cstdint>
#include <string>
#include <vector>

namespace kiki::native::save_snapshots {
struct Identity {
    std::wstring profile;
    std::filesystem::path game;
    std::filesystem::path engine;
    std::wstring engineName;
    // A stored ROM member has the same identity as its extracted executable.
    // Zero bytes means hash the complete file (the existing caller contract).
    std::uint64_t gameOffset = 0;
    std::uint64_t gameBytes = 0;
};
struct Snapshot {
    std::wstring id;
    std::wstring description;
    std::uintmax_t bytes = 0;
};
struct PlayerScope {
    std::string uuid;
    std::wstring description;
};
bool supported(const std::wstring& profile);
// Snapshots are explicit maintenance operations, never normal launch prerequisites.
// Explicit shared IC references are backed up; identities are evidence only.
// No symlinks or junctions are traversed.
// Normal launches skip backups, but never an interrupted restore
// or a state already locked by a running game. Missing fresh state is allowed.
bool directLaunchAllowed(const std::filesystem::path& state, std::wstring* error);
bool capture(const std::filesystem::path& state, const Identity& identity,
             Snapshot* result, std::wstring* error);
std::vector<Snapshot> list(const std::filesystem::path& state, std::wstring* error);
bool restore(const std::filesystem::path& state, const Identity& identity,
             const std::wstring& id, std::wstring* error);
// Separate, explicit operation. Table rollback never rewinds local or shared IC.
std::vector<PlayerScope> players(const std::filesystem::path& state, const Identity& identity,
                                const std::wstring& id, std::wstring* error);
bool restorePlayer(const std::filesystem::path& state, const Identity& identity,
                   const std::wstring& id, const std::string& uuid, std::wstring* error);
// A failed/interrupted restore blocks subsequent launches until recovered.
bool recover(const std::filesystem::path& state, std::wstring* error);
#ifdef KIKI_SAVE_SNAPSHOT_TEST_HOOKS
bool testActivateSnapshot(const std::filesystem::path& source,
                          const std::filesystem::path& destination, std::wstring* error);
#endif
}
