#pragma once
#include "IcPlayerStore.h"
#include <atomic>
#include <filesystem>
#include <set>
#include <functional>

namespace kiki::native::ic::recovery {
// Lite keeps a versioned player store inside its portable settings document.
bool loadPortable(const json::Value &settings, PlayerStore &store, std::wstring *error);
bool readPortable(const std::filesystem::path &file, PlayerStore &store, std::wstring *error);
bool importPlayer(const Player &source, bool replace, const std::filesystem::path &destination,
                  std::filesystem::path *backup, std::wstring *error);
struct Candidate {
    std::string uuid, name;
    std::vector<std::filesystem::path> saves, playerStores;
};
struct Scan {
    std::vector<Candidate> candidates;
    std::vector<std::wstring> warnings;
    std::wstring error;
};
// Bounded, read-only discovery; never traverse redirected paths or ROM assets.
Scan scan(const std::filesystem::path &root, const std::atomic<bool> &cancel);
bool writersStopped(std::wstring *error);
// Restore an original UUID as a separate player, or select the existing player.
// The caller must stop its own runtime before calling. Other writers are checked
// here. Game saves are evidence only and are never written.
bool restore(const Candidate &candidate, const std::filesystem::path &store,
             const std::string &name, std::filesystem::path *backup,
             std::wstring *error,
             const std::function<bool(std::wstring *)> &checkWriters = writersStopped);
}  // namespace kiki::native::ic::recovery
