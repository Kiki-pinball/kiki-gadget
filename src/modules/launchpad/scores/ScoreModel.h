#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace kiki::native::scores {

// Premium and LE run the same game software, and Kiki's shared Premium/LE
// image reports the Premium game number while older records carry the LE
// profile edition. Scores therefore group by model class: Pro on its own,
// Premium and LE together. Recorded results keep the model token the
// machine reported (PRO, PRE or LE); only grouping and display use the class.
inline constexpr size_t kModelClassCount = 2;
// 0 = Pro, 1 = Premium/LE; kModelClassCount for any other token.
size_t modelClassIndex(const std::string &model);
std::wstring modelClassLabel(size_t index);  // L"Pro", L"Premium/LE"
// The recorded model tokens a class covers; the first names its reset record.
std::vector<std::string> modelsInClass(size_t index);

struct Game {
    std::string id, name, logo;
    std::array<std::optional<uint64_t>, kModelClassCount> scores{}; // by model class
    std::array<std::optional<uint64_t>, kModelClassCount> achievedUnix{};
};

bool parseCatalogue(const std::string &text, std::vector<Game> *games);
// Returns the number of unreadable/invalid records. Missing records are normal.
unsigned loadScores(const std::filesystem::path &root, const std::string &player,
                    std::vector<Game> *games);
std::wstring scoreText(std::optional<uint64_t> score);

}  // namespace kiki::native::scores
