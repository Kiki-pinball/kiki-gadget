#pragma once

#include "../../../core/Json.h"
#include <filesystem>
#include <optional>
#include <string>
#include <vector>
#include <windows.h>

namespace kiki::native::achievements {

struct Catalogue {
    std::string gameId;
    json::Value document;
    std::string savedBytes;
};

struct AwardProgress {
    bool earned = false;
    uint64_t progress = 0;
    std::optional<uint64_t> earnedUnix;
};
// Reads one explicitly selected player's file; never infers awards from thresholds.
bool loadAwardProgress(const std::filesystem::path &file, const std::string &uuid,
                      std::map<std::string, AwardProgress> *awards, std::wstring *error,
                      const std::string &historyGame = {});
std::string achievementDisplayText(std::string value);
std::string achievementGameFamily(std::string gameId);
bool prepareHighScores(const std::filesystem::path &state,
                       const std::filesystem::path &scoresRoot, std::wstring *error);
// Imports completed awards without changing the version-owned save, then
// points that game's runtime at the shared player/game history.
bool prepareAchievementHistory(const std::wstring &profile,
                               const std::filesystem::path &state,
                               const std::filesystem::path &historyRoot,
                               std::wstring *error);

class Library {
public:
    bool initialize(const std::filesystem::path &root, HINSTANCE resources,
                    std::wstring *error);
    std::vector<std::string> profiles(std::wstring *error) const;
    bool load(const std::string &profile, Catalogue *catalogue,
              std::wstring *error) const;
    bool save(Catalogue *catalogue, std::wstring *error) const;
    bool importImage(Catalogue *catalogue, size_t entry,
                     const std::filesystem::path &source, std::wstring *error) const;
    bool importSnapshots(const std::filesystem::path &snapshots,
                         std::wstring *report, std::wstring *error) const;
    bool useForGame(const Catalogue &catalogue, const std::wstring &profile,
                    const std::filesystem::path &state, std::wstring *error) const;
    bool provisionForGame(const std::wstring &profile,
                          const std::filesystem::path &state, std::wstring *error) const;
    std::filesystem::path cataloguePath(const Catalogue &catalogue) const;
    std::filesystem::path imagePath(const Catalogue &catalogue, size_t entry) const;
    bool imageBytes(const Catalogue &catalogue, size_t entry, std::string *bytes) const;
    const std::filesystem::path &root() const { return root_; }
    static bool validate(const json::Value &document, std::wstring *error);
    void useBundledCatalogues() { bundled_ = true; }
    void setDataRoot(const std::filesystem::path &path) { dataRoot_ = path; }
private:
    std::filesystem::path root_;
    std::filesystem::path dataRoot_;
    HINSTANCE resources_ = nullptr;
    bool bundled_ = false;
};

std::string text(const json::Value &object, const char *key);
void setField(json::Value *object, const std::string &key, json::Value value);
void setEntry(Catalogue *catalogue, size_t index, json::Value value);

} // namespace kiki::native::achievements
