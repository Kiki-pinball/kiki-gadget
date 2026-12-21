#include "ScoreModel.h"
#include "../../../platform/windows/RecordedTime.h"
#include "../../../core/Json.h"

#include <algorithm>
#include <fstream>
#include <set>
#if defined(_WIN32)
#include <windows.h>
#endif

namespace kiki::native::scores {
namespace {
std::string field(const json::Value &value, const char *name) {
    const auto *item = value.find(name);
    return item && item->isString() ? item->string() : std::string{};
}
bool identifier(const std::string &text) {
    return !text.empty() && std::all_of(text.begin(), text.end(), [](char c) {
        return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
    });
}
bool uuid(const std::string &text) {
    if (text.size() != 36) return false;
    for (size_t i = 0; i < text.size(); ++i) {
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (text[i] != '-') return false;
        } else if (!((text[i] >= '0' && text[i] <= '9') ||
                     (text[i] >= 'a' && text[i] <= 'f') ||
                     (text[i] >= 'A' && text[i] <= 'F'))) return false;
    }
    return true;
}
std::string readRecord(const std::filesystem::path &path) {
    char bytes[4097];
#if defined(_WIN32)
    // Score publication uses atomic replacement. A viewer must not lock it out.
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return {};
    DWORD count = 0;
    const bool ok = ReadFile(file, bytes, sizeof(bytes), &count, nullptr) != FALSE;
    CloseHandle(file);
    if (!ok || count > 4096) return {};
#else
    std::ifstream file(path, std::ios::binary);
    file.read(bytes, sizeof(bytes));
    const auto count = file.gcount();
    if (file.bad() || count > 4096) return {};
#endif
    return std::string(bytes, static_cast<size_t>(count));
}
}

bool parseCatalogue(const std::string &text, std::vector<Game> *games) {
    if (!games) return false;
    games->clear();
    json::Value value;
    if (!json::parse(text, &value) || !value.isArray()) return false;
    std::set<std::string> seen;
    std::vector<Game> result;
    for (const auto &entry : value.array()) {
        Game game{field(entry, "game_id"), field(entry, "name"), field(entry, "logo"), {}, {}};
        if (!identifier(game.id) || game.name.empty() || !identifier(game.logo) ||
            !seen.insert(game.id).second) return false;
        result.push_back(std::move(game));
    }
    *games = std::move(result);
    return true;
}

size_t modelClassIndex(const std::string &model) {
    if (model == "PRO") return 0;
    if (model == "PRE" || model == "LE") return 1;
    return kModelClassCount;
}

std::wstring modelClassLabel(size_t index) {
    return index == 0 ? L"Pro" : index == 1 ? L"Premium/LE" : L"";
}

std::vector<std::string> modelsInClass(size_t index) {
    if (index == 0) return {"PRO"};
    if (index == 1) return {"LE", "PRE"};
    return {};
}

unsigned loadScores(const std::filesystem::path &root, const std::string &player,
                    std::vector<Game> *games) {
    if (!games) return 0;
    for (auto &game : *games) {game.scores = {};game.achievedUnix = {};}
    if (player.empty()) return 0;
    if (!uuid(player) || root.empty()) return 1;
    unsigned failures = 0;
    // The runtime keeps one record per model token; the class shows the higher.
    const char *models[] = {"PRO", "PRE", "LE"};
    for (auto &game : *games) {
        if (!identifier(game.id)) { ++failures; continue; }
        for (const char *model : models) {
            const std::string id = game.id + "_" + model;
            const auto path = root / id / (player + ".json");
            std::error_code error;
            if (!std::filesystem::exists(path, error)) {
                if (error) ++failures;
                continue;
            }
            const auto bytes = readRecord(path);
            json::Value value;
            uint64_t score = 0, schema = 0;
            if (bytes.empty() || !json::parse(bytes, &value) ||
                field(value, "game_id") != id || field(value, "user_uuid") != player ||
                !value.find("schema") || !value.find("schema")->unsignedInteger(&schema) || schema != 1 ||
                !value.find("score") || !value.find("score")->unsignedInteger(&score)) {
                ++failures;
                continue;
            }
            const size_t index = modelClassIndex(model);
            if (game.scores[index] && score <= *game.scores[index]) continue;
            game.scores[index] = score;
            game.achievedUnix[index] = recordedTime(value,"achieved_unix");
        }
    }
    return failures;
}

std::wstring scoreText(std::optional<uint64_t> score) {
    if (!score) return L"\u2014";
    std::wstring text = std::to_wstring(*score);
    for (int at = static_cast<int>(text.size()) - 3; at > 0; at -= 3)
        text.insert(static_cast<size_t>(at), 1, L',');
    return text;
}

}  // namespace kiki::native::scores
