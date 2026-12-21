#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace kiki::native::scores {

struct HistoryEntry {
    std::string id, game, model, version, player, location;
    uint64_t score = 0, playedUnix = 0;
    bool eligible = false;
    // Previous parser identities, used to deduplicate corrected records.
    std::vector<std::string> legacyIds{};
};
struct HistorySource { std::string profile; std::filesystem::path state; };

// Only explicit player results from completed standard games are accepted.
std::vector<HistoryEntry> parseScoreEvent(const std::string &line, const std::string &profile);
// Highest completed eligible slot, independent of local player UUIDs.
std::vector<HistoryEntry> parseCommunityScoreEvent(const std::string &line, const std::string &profile,
                                                  bool *unresolved = nullptr);
std::string encodeScoreEntry(const HistoryEntry &entry);
std::wstring scoreHistoryTranscript(const std::string &game,
                                   const std::vector<HistoryEntry> &entries);
unsigned loadScoreHistory(const std::filesystem::path &root, const std::string &player,
                          std::vector<HistoryEntry> *entries);
// Reset affects the personal best of one model class only (see ScoreModel.h);
// transcripts and community results survive.
bool resetPersonalBest(const std::filesystem::path &root, const std::string &player,
                       const std::string &game, size_t modelClass, uint64_t now);
unsigned personalBests(const std::filesystem::path &root, const std::string &player,
                       const std::vector<HistoryEntry> &entries, std::vector<struct Game> *games);

class HistoryArchive {
public:
    unsigned collect(const std::filesystem::path &root, const std::vector<HistorySource> &sources,
                     const std::atomic<bool> &cancel);
private:
    std::map<std::filesystem::path, std::pair<uintmax_t, std::filesystem::file_time_type>> revisions_;
};
} // namespace kiki::native::scores
