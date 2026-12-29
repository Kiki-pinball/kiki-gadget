#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "../../../platform/windows/RecordedTime.h"
#include "AchievementLibrary.h"
#include "../../../platform/windows/CentralDataRoot.h"
#include "../../../platform/windows/PortableEnvironment.h"
#include "insider/AchievementSeeds.h"
#include "../artwork/InsiderArtwork.h"

#include <algorithm>
#include <fstream>
#include <set>
#include <functional>
#include <sstream>

namespace kiki::native::achievements {
namespace fs = std::filesystem;
namespace {
bool fail(std::wstring *error, const std::wstring &message) {
    if (error) *error = message;
    return false;
}
bool identifier(const std::string &s) {
    return !s.empty() && s.size() <= 128 && s != "." && s != ".." &&
        s.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.-") == std::string::npos;
}
bool pngName(const std::string &s) {
    return identifier(s) && s.size() > 4 && s.substr(s.size() - 4) == ".png";
}
bool read(const fs::path &path, std::string *bytes, size_t limit) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    if (!stream || stream.tellg() < 0 || static_cast<uint64_t>(stream.tellg()) > limit) return false;
    bytes->resize(static_cast<size_t>(stream.tellg()));
    stream.seekg(0);
    return static_cast<bool>(stream.read(bytes->data(), bytes->size()));
}
bool png(const fs::path &path) {
    std::string bytes;
    return read(path, &bytes, 2 * 1024 * 1024) && bytes.size() >= 8 &&
        bytes.compare(0, 8, "\x89PNG\r\n\x1a\n", 8) == 0;
}
bool writeAtomic(const fs::path &path, const std::string &bytes, std::wstring *error) {
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    if (ec) return fail(error, L"Could not create the achievement library folder.");
    const fs::path temporary = path.wstring() + L".tmp-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64());
    HANDLE file = CreateFileW(extendedLengthPath(temporary.wstring()).c_str(), GENERIC_WRITE, 0,
        nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return fail(error, L"Could not stage the achievement library file.");
    DWORD written = 0;
    const bool ok = WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) &&
        written == bytes.size() && FlushFileBuffers(file);
    CloseHandle(file);
    const bool moved = ok && MoveFileExW(extendedLengthPath(temporary.wstring()).c_str(),
        extendedLengthPath(path.wstring()).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    if (!moved) { DeleteFileW(extendedLengthPath(temporary.wstring()).c_str()); return fail(error, L"Could not save the achievement library file."); }
    return true;
}
const json::Value::Array &entries(const Catalogue &c) { return c.document.find("achievements")->array(); }

// One line naming the catalogue a game's managed images came from: the
// saved JSON's size and FNV-1a 64-bit hash plus its image entry count. Any
// edit to the bundled catalogue changes it, which is all the provisioning
// marker needs; the images themselves are named by that JSON.
std::string catalogueFingerprint(const Catalogue &c) {
    std::uint64_t hash = 14695981039346656037ULL;
    for (const unsigned char byte : c.savedBytes) {
        hash ^= byte;
        hash *= 1099511628211ULL;
    }
    size_t images = 0;
    for (const auto &entry : entries(c)) {
        const auto *image = entry.find("image");
        if (image && !image->isNull()) ++images;
    }
    return std::to_string(c.savedBytes.size()) + ":" + std::to_string(hash) + ":" +
        std::to_string(images) + "\n";
}
}

std::string text(const json::Value &object, const char *key) {
    const auto *v = object.find(key);
    return v && v->isString() ? v->string() : std::string();
}

std::string achievementDisplayText(std::string value) {
    for (const std::string prefix : {"Local: ", "Local experiment: ", "Local "})
        if (value.rfind(prefix, 0) == 0) value.erase(0, prefix.size());
    return value;
}

namespace {
struct HistoryLock {
    HANDLE handle = INVALID_HANDLE_VALUE;
    ~HistoryLock() { if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle); }
    bool acquire(const fs::path &path) {
        handle = CreateFileW(extendedLengthPath(path.wstring()).c_str(), GENERIC_READ | GENERIC_WRITE,
            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        OVERLAPPED overlap{};
        return handle != INVALID_HANDLE_VALUE && LockFileEx(handle,
            LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, MAXDWORD, MAXDWORD, &overlap);
    }
};

bool completed(const json::Value &entry) {
    const auto *value = entry.find("completed");
    return value && value->isBoolean() && value->boolean();
}

bool importAchievementHistory(const fs::path &source, const fs::path &root,
                              const std::string &game, const std::string &version,
                              std::wstring *error) {
    std::string bytes, parseError;
    json::Value save;
    if (!read(source, &bytes, 262143) || !json::parse(bytes, &save, &parseError, 262143))
        return fail(error, L"An existing achievement save could not be read: " + source.wstring());
    std::string uuid = text(save, "user_uuid");
    if (uuid.size() != 36 || uuid[8] != '-' || uuid[13] != '-' || uuid[18] != '-' || uuid[23] != '-' ||
        uuid.find_first_not_of("0123456789abcdefABCDEF-") != std::string::npos ||
        uuid == "00000000-0000-0000-0000-000000000000" || utf8(source.stem().wstring()) != uuid)
        return fail(error, L"An existing achievement save has a different or missing player identity.");
    std::transform(uuid.begin(), uuid.end(), uuid.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const auto *updates = save.find("achievements");
    if (!updates || !updates->isArray()) return true;
    if (std::none_of(updates->array().begin(), updates->array().end(), completed)) return true;
    const auto family = achievementGameFamily(game);
    if (!identifier(family)) return fail(error, L"Invalid achievement game family.");
    const auto directory = root / family;
    std::error_code ec;
    fs::create_directories(directory, ec);
    if (ec) return fail(error, L"The achievement history folder could not be created.");
    HistoryLock lock;
    if (!lock.acquire(directory / (uuid + ".lock")))
        return fail(error, L"Achievement history is busy or unavailable. Refresh to retry.");
    const auto destination = directory / (uuid + ".json");
    const bool exists = fs::exists(destination, ec);
    if (ec) return fail(error, L"Achievement history could not be inspected.");
    json::Value::Array earned, lore;
    std::string generation;
    if (exists) {
        json::Value document;
        uint64_t schema = 0;
        if (!read(destination, &bytes, 262143) || !json::parse(bytes, &document, &parseError, 262143) ||
            !document.find("schema") || !document.find("schema")->unsignedInteger(&schema) || (schema != 1 && schema != 2) ||
            text(document, "user_uuid") != uuid || text(document, "game_id") != family ||
            !document.find("achievements") || !document.find("achievements")->isArray() ||
            !document.find("lore") || !document.find("lore")->isArray())
            return fail(error, L"Existing achievement history is invalid; it has been left untouched.");
        if (schema == 2) {
            generation = text(document, "generation");
            if (!identifier(generation)) return fail(error, L"Invalid achievement rollback generation.");
        }
        earned = document.find("achievements")->array();
        lore = document.find("lore")->array();
    }
    std::set<std::string> keys, loreKeys;
    for (const auto &entry : earned) {
        const auto key = text(entry, "achievement_key");
        if (!identifier(key) || !completed(entry) || !keys.insert(key).second)
            return fail(error, L"Existing achievement history has invalid or duplicate awards.");
    }
    for (const auto &entry : lore) {
        const auto key = text(entry, "achievement_key");
        if (!keys.count(key) || !loreKeys.insert(key).second)
            return fail(error, L"Existing achievement lore has invalid or duplicate records.");
    }
    if (keys != loreKeys) return fail(error, L"Existing achievement lore is incomplete.");
    // The ledger's generation is authoritative after an explicit rollback.
    // Never import retained awards from another version or an older snapshot.
    if (!generation.empty() && text(save, "achievement_history_generation") != generation) return true;
    bool changed = false;
    for (const auto &entry : updates->array()) {
        if (!completed(entry)) continue;
        const auto key = text(entry, "achievement_key");
        if (!identifier(key)) return fail(error, L"An earned achievement has an invalid key.");
        if (!keys.insert(key).second) continue;
        earned.push_back(entry);
        lore.emplace_back(json::Value::Object{
            {"achievement_key", json::Value(key)},
            {"first_game_id", json::Value(game)},
            {"first_game_version", json::Value(version)},
            {"first_earned_unix", json::Value()},
            {"source", json::Value(std::string("imported_save"))}});
        changed = true;
    }
    if (!changed) return true;
    json::Value::Object record{{"schema", json::Value(json::Number{generation.empty() ? "1" : "2"})},
        {"user_uuid", json::Value(uuid)}, {"game_id", json::Value(family)},
        {"achievements", json::Value(earned)}, {"lore", json::Value(lore)}};
    if (!generation.empty()) record["generation"] = json::Value(generation);
    const auto encoded = json::encode(json::Value(record));
    if (encoded.size() >= 262144 || json::encode(json::Value(earned)).size() * 2 + 128 >= 262144)
        return fail(error, L"Achievement history exceeds the runtime's supported size.");
    return writeAtomic(destination, encoded, error);
}
}

std::string achievementGameFamily(std::string gameId) {
    // Keep this storage identity rule aligned with the IC history contract.
    // The catalogue and earned history use the same game-family identity.
    for (const std::string suffix : {"_PRO", "_PRE", "_PREMIUM", "_LE"}) {
        if (gameId.size() > suffix.size() &&
            gameId.compare(gameId.size() - suffix.size(), suffix.size(), suffix) == 0) {
            gameId.resize(gameId.size() - suffix.size());
            break;
        }
    }
    return gameId;
}

bool prepareAchievementHistory(const std::wstring &profile, const fs::path &state,
                               const fs::path &historyRoot, std::wstring *error) {
    const auto slash = profile.find(L'/');
    if (slash == std::wstring::npos || !identifier(utf8(profile.substr(0, slash))) ||
        !identifier(utf8(profile.substr(slash + 1))) || state.empty() || historyRoot.empty())
        return fail(error, L"Achievement history requires a game, version, and save location.");
    const auto game = utf8(profile.substr(0, slash)), version = utf8(profile.substr(slash + 1));
    if (!identifier(achievementGameFamily(game))) return fail(error, L"Invalid achievement game family.");
    const auto pointer = state / L"local_ic" / L"achievement_history.conf";
    std::error_code ec;
    const auto absoluteRoot = fs::absolute(historyRoot, ec).lexically_normal();
    if (ec) return fail(error, L"The achievement history path is invalid.");
    const auto configured = utf8(absoluteRoot.generic_wstring());
    const bool pointerExists = fs::exists(pointer, ec);
    if (ec) return fail(error, L"The achievement history setting could not be inspected.");
    std::string previous;
    if (pointerExists) {
        if (!read(pointer, &previous, 32768))
            return fail(error, L"The achievement history setting could not be read.");
        previous = trimDataReference(previous);
        if (previous != configured) {
            if (replacesPortableDataReference(fs::path(wide(previous)), absoluteRoot, L"achievement-history"))
                return writeAtomic(pointer, configured, error);
            return fail(error, L"This game points to a different achievement history. Its setting was preserved.");
        }
    }
    // Central storage starts fresh; never import old table-owned history.
    if (isCentralDataReference(absoluteRoot, L"achievement-history"))
        return pointerExists || writeAtomic(pointer, configured, error);
    const auto saves = state / L"local_ic" / L"player_data";
    const bool hasSaves = fs::exists(saves, ec);
    if (ec) return fail(error, L"Saved achievements could not be inspected.");
    if (hasSaves) {
        fs::directory_iterator iterator(saves, ec), end;
        if (ec) return fail(error, L"Saved achievements could not be listed.");
        for (; iterator != end; iterator.increment(ec)) {
            if (ec) return fail(error, L"Saved achievements could not be listed.");
            const auto &file = iterator->path();
            if (file.extension() != L".json" || file.stem().wstring().size() != 36) continue;
            if (!importAchievementHistory(file, absoluteRoot, game, version, error)) return false;
        }
        if (ec) return fail(error, L"Saved achievements could not be listed.");
    }
    return pointerExists || writeAtomic(pointer, configured, error);
}

bool prepareHighScores(const fs::path &state, const fs::path &scoresRoot, std::wstring *error) {
    if (state.empty() || scoresRoot.empty()) return fail(error, L"High scores require a save location.");
    std::error_code ec;
    const auto root = fs::absolute(scoresRoot, ec).lexically_normal();
    if (ec) return fail(error, L"The high-score path is invalid.");
    const auto setting = utf8(root.generic_wstring());
    const auto pointer = state / L"local_ic" / L"high_scores.conf";
    const bool exists = fs::exists(pointer, ec);
    if (ec) return fail(error, L"The high-score setting could not be inspected.");
    if (exists) {
        std::string previous;
        if (!read(pointer, &previous, 32768))
            return fail(error, L"The high-score setting could not be read.");
        previous = trimDataReference(previous);
        if (previous != setting && replacesPortableDataReference(fs::path(wide(previous)), root, L"high-scores"))
            return writeAtomic(pointer, setting, error);
        if (previous != setting)
            return fail(error, L"This game points to different high-score storage. Its setting was preserved.");
        return true;
    }
    return writeAtomic(pointer, setting, error);
}

bool loadAwardProgress(const fs::path &file, const std::string &uuid,
                      std::map<std::string, AwardProgress> *awards, std::wstring *error,
                      const std::string &historyGame) {
    awards->clear();
    if (error) error->clear();
    std::string bytes, parseError;
    json::Value document;
    if (!read(file, &bytes, 4 * 1024 * 1024))
        return fail(error, L"No saved progress for this player and game yet.");
    if (!json::parse(bytes, &document, &parseError, 4 * 1024 * 1024) ||
        text(document, "user_uuid") != uuid)
        return fail(error, L"Saved progress could not be read for the selected player.");
    if (!historyGame.empty()) {
        uint64_t schema = 0;
        const auto *value = document.find("schema");
        if (text(document, "game_id") != historyGame || !value ||
            !value->unsignedInteger(&schema) || (schema != 1 && schema != 2) ||
            (schema == 2 && !identifier(text(document, "generation"))))
            return fail(error, L"Achievement history does not match the selected game.");
    }
    const auto *items = document.find("achievements");
    if (!items || !items->isArray())
        return fail(error, L"No achievement progress has been recorded yet.");
    for (const auto &item : items->array()) {
        const auto key = text(item, "achievement_key");
        if (key.empty()) continue;
        auto &award = (*awards)[key];
        const auto *completed = item.find("completed");
        award.earned = award.earned || (completed && completed->isBoolean() && completed->boolean());
        uint64_t progress = 0;
        if (const auto *p = item.find("progress"); p && p->unsignedInteger(&progress))
            award.progress = std::max(award.progress, progress);
    }
    if(const auto *lore=document.find("lore");lore && lore->isArray()) {
        for(const auto &entry:lore->array()) {
            const auto found=awards->find(text(entry,"achievement_key"));
            if(found==awards->end() || !found->second.earned)continue;
            const auto when=recordedTime(entry,"first_earned_unix");
            if(when && (!found->second.earnedUnix || *when<*found->second.earnedUnix))
                found->second.earnedUnix=when;
        }
    }
    return true;
}
void setField(json::Value *object, const std::string &key, json::Value value) {
    auto fields = object->object(); fields[key] = std::move(value); *object = json::Value(std::move(fields));
}
void setEntry(Catalogue *catalogue, size_t index, json::Value value) {
    auto values = entries(*catalogue); if (index >= values.size()) return;
    values[index] = std::move(value); setField(&catalogue->document, "achievements", json::Value(std::move(values)));
}

bool Library::validate(const json::Value &doc, std::wstring *error) {
    const auto *schema = doc.find("schema_version"), *list = doc.find("achievements");
    uint64_t version = 0;
    if (!doc.isObject() || !schema || !schema->unsignedInteger(&version) || version != 1 ||
        !identifier(text(doc, "game_id")) || !identifier(achievementGameFamily(text(doc, "game_id"))) ||
        !list || !list->isArray() || list->array().size() > 512)
        return fail(error, L"Expected a version-1 achievement catalogue with a game-family ID.");
    std::set<std::string> keys, codes;
    for (const auto &entry : list->array()) {
        if (!entry.isObject() || !identifier(text(entry, "key")) ||
            !keys.insert(text(entry, "key")).second)
            return fail(error, L"Achievement keys must be valid and unique.");
        const auto *code = entry.find("code");
        if (code && (!code->isString() || !identifier(code->string()) || !codes.insert(code->string()).second))
            return fail(error, L"Supplied achievement codes must be valid and unique.");
        for (const char *field : {"title", "description", "category"}) {
            const auto *value = entry.find(field);
            if (!value || !value->isString() || value->string().size() > 1024)
                return fail(error, L"Missing or invalid achievement text field: " + wide(field));
        }
        for (const char *field : {"objective", "property", "difficulty"}) {
            const auto *value = entry.find(field);
            if (value && (!value->isString() || value->string().size() > 1024))
                return fail(error, L"Invalid achievement text field: " + wide(field));
        }
        const std::string objective = text(entry, "objective"), property = text(entry, "property");
        const auto *enabled = entry.find("enabled");
        if (enabled && !enabled->isBoolean()) return fail(error, L"Enabled must be a boolean.");
        if (text(entry, "title").empty() || text(entry, "category").empty() ||
            (!objective.empty() && !identifier(objective)) || (!property.empty() && !identifier(property)))
            return fail(error, L"Each achievement needs a title, category, and valid supplied objective or property.");
        uint64_t points = 0, minimum = 0, maximum = 1;
        const auto *p = entry.find("points"), *lo = entry.find("progress_min"), *hi = entry.find("progress_max");
        if (!p || !p->unsignedInteger(&points) || points > 999999999)
            return fail(error, L"Points must be nonnegative.");
        if ((lo && !lo->unsignedInteger(&minimum)) || (hi && !hi->unsignedInteger(&maximum)) ||
            maximum > 999999999 || maximum <= minimum)
            return fail(error, L"Progress maximum must exceed minimum.");
        const auto difficulty = text(entry, "difficulty");
        if (entry.find("difficulty") && difficulty != "easy" && difficulty != "medium" && difficulty != "hard")
            return fail(error, L"Difficulty must be easy, medium, or hard.");
        const auto *image = entry.find("image");
        if (!image || (!image->isNull() && (!image->isObject() || !pngName(text(*image, "file")) ||
            (image->find("name") && (!image->find("name")->isString() || text(*image, "name").empty())))))
            return fail(error, L"Image must be null or have a PNG filename and an optional name.");
    }
    if (json::encode(doc).size() > 1024 * 1024) return fail(error, L"The catalogue exceeds 1 MiB.");
    if (error) error->clear();
    return true;
}

bool Library::initialize(const fs::path &root, HINSTANCE resources, std::wstring *error) {
    root_ = root;
    resources_ = resources;
    if (bundled_ && dataRoot_.empty()) dataRoot_ = centralDataRoot();
    if (bundled_) { if (error) error->clear(); return true; }
    for (const auto &seed : kAchievementSeeds) {
        const fs::path target = root_ / seed.path;
        std::error_code ec;
        if (fs::exists(target, ec)) continue; // Never replace user edits with bundled defaults.
        if (ec) return fail(error, L"Could not inspect the achievement library.");
        HRSRC resource = FindResourceW(resources, seed.id, MAKEINTRESOURCEW(10));
        HGLOBAL loaded = resource ? LoadResource(resources, resource) : nullptr;
        const auto *data = loaded ? static_cast<const char *>(LockResource(loaded)) : nullptr;
        if (!data || !writeAtomic(target, std::string(data, SizeofResource(resources, resource)), error))
            return fail(error, L"Could not install bundled achievement library resources.");
    }
    if (error) error->clear();
    return true;
}

std::vector<std::string> Library::profiles(std::wstring *error) const {
    std::vector<std::string> result;
    if (bundled_) {
        for (const auto &seed : kAchievementSeeds) {
            const auto path = fs::path(seed.path);
            if (path.filename() == L"achievements.json") result.push_back(utf8(path.parent_path().generic_wstring()));
        }
        std::sort(result.begin(), result.end());
        if (error) error->clear();
        return result;
    }
    std::error_code ec;
    for (fs::directory_iterator game(root_, ec), end; !ec && game != end; game.increment(ec)) {
        if (!game->is_directory(ec) || !identifier(utf8(game->path().filename().wstring()))) continue;
        if (fs::is_regular_file(game->path() / "achievements.json", ec))
            result.push_back(utf8(game->path().filename().wstring()));
    }
    if (ec && error) *error = L"Could not enumerate achievement libraries.";
    std::sort(result.begin(), result.end()); return result;
}

bool Library::load(const std::string &profile, Catalogue *catalogue, std::wstring *error) const {
    if (!identifier(profile) || achievementGameFamily(profile) != profile)
        return fail(error, L"Invalid catalogue game family.");
    Catalogue candidate;
    candidate.gameId = profile;
    std::string parseError;
    bool loaded = false;
    if (bundled_) {
        const auto wanted = fs::path(wide(profile)) / L"achievements.json";
        for (const auto &seed : kAchievementSeeds) if (fs::path(seed.path) == wanted) {
            const auto resource = FindResourceW(resources_, seed.id, MAKEINTRESOURCEW(10));
            const auto handle = resource ? LoadResource(resources_, resource) : nullptr;
            const auto *data = handle ? static_cast<const char *>(LockResource(handle)) : nullptr;
            if (data) { candidate.savedBytes.assign(data, SizeofResource(resources_, resource)); loaded = true; }
            break;
        }
    } else loaded = read(cataloguePath(candidate), &candidate.savedBytes, 1024 * 1024);
    if (!loaded ||
        !json::parse(candidate.savedBytes, &candidate.document, &parseError, 1024 * 1024))
        return fail(error, L"Could not read achievement JSON: " + wide(parseError));
    if (!validate(candidate.document, error)) return false;
    if (text(candidate.document, "game_id") != candidate.gameId)
        return fail(error, L"The catalogue game family does not match its folder.");
    *catalogue = std::move(candidate); return true;
}

fs::path Library::cataloguePath(const Catalogue &c) const { return root_ / fs::path(wide(c.gameId)) / "achievements.json"; }
fs::path Library::imagePath(const Catalogue &c, size_t index) const {
    if (index >= entries(c).size()) return {};
    const auto *image = entries(c)[index].find("image");
    if (!image || image->isNull() || !pngName(text(*image, "file"))) return {};
    return cataloguePath(c).parent_path() / "images" / fs::path(wide(text(*image, "file")));
}

bool Library::imageBytes(const Catalogue &c, size_t index, std::string *bytes) const {
    const auto path = imagePath(c, index);
    if (path.empty()) return false;
    if (!bundled_) return read(path, bytes, 2 * 1024 * 1024);
    const auto file = path.filename();
    const auto legacy = dataRoot_ / "assets/achievements" / wide(achievementBadgeFamily(c.gameId)) / "images" / file;
    const auto cache = insider_artwork::directory(dataRoot_, insider_artwork::Kind::Badges);
    if (insider_artwork::readPng(legacy, bytes) || insider_artwork::readPng(cache / file, bytes))
        return true;

    // The same reference always gets the same offline medal in the viewer
    // and in the runtime, regardless of list order or selected player.
    std::uint32_t hash = 2166136261u;
    for (unsigned char c : utf8(file.wstring())) hash = (hash ^ c) * 16777619u;
    const auto id = kAchievementDefaultBadges[hash % std::size(kAchievementDefaultBadges)];
    const auto resource = FindResourceW(resources_, id, MAKEINTRESOURCEW(10));
    const auto loaded = resource ? LoadResource(resources_, resource) : nullptr;
    const auto data = loaded ? static_cast<const char *>(LockResource(loaded)) : nullptr;
    if (!data) return false;
    bytes->assign(data, SizeofResource(resources_, resource));
    return true;
}

bool Library::save(Catalogue *c, std::wstring *error) const {
    if (!c || !validate(c->document, error)) return false;
    if (text(c->document, "game_id") != c->gameId)
        return fail(error, L"The catalogue identity cannot be changed here.");
    for (size_t i = 0; i < entries(*c).size(); ++i) {
        const auto path = imagePath(*c, i);
        if (!path.empty() && !png(path)) return fail(error, L"Missing or invalid PNG: " + path.wstring());
    }
    const fs::path path = cataloguePath(*c);
    std::string current;
    if (!read(path, &current, 1024 * 1024) || current != c->savedBytes)
        return fail(error, L"The JSON changed outside this editor. Reload it before saving.");
    if (!CopyFileW(extendedLengthPath(path.wstring()).c_str(), extendedLengthPath(path.wstring() + L".bak").c_str(), FALSE))
        return fail(error, L"Could not back up the current achievement JSON.");
    const auto bytes = json::encode(c->document) + "\n";
    if (!writeAtomic(path, bytes, error)) return false;
    c->savedBytes = bytes; return true;
}

bool Library::importImage(Catalogue *c, size_t index, const fs::path &source, std::wstring *error) const {
    if (!c || index >= entries(*c).size() || !png(source)) return fail(error, L"Select a PNG image no larger than 2 MiB.");
    const std::string filename = "badge-" + std::to_string(GetCurrentProcessId()) + "-" + std::to_string(GetTickCount64()) + ".png";
    const auto target = cataloguePath(*c).parent_path() / "images" / filename;
    std::string bytes;
    if (!read(source, &bytes, 2 * 1024 * 1024) || !writeAtomic(target, bytes, error)) return false;
    auto entry = entries(*c)[index];
    setField(&entry, "image", json::Value(json::Value::Object{{"file", json::Value(filename)}}));
    setEntry(c, index, std::move(entry)); return true;
}

bool Library::provisionForGame(const std::wstring &profile, const fs::path &state,
                              std::wstring *error) const {
    if (error) error->clear();
    if (!bundled_) return fail(error, L"Runtime preparation requires the bundled catalogue.");
    if (state.empty() || profile.empty()) return true;
    const std::string selected = utf8(profile);
    const auto slash = selected.find('/');
    if (slash == std::string::npos || !identifier(selected.substr(0, slash)) ||
        !identifier(selected.substr(slash + 1)))
        return fail(error, L"Invalid achievement runtime profile.");
    const auto family = achievementGameFamily(selected.substr(0, slash));
    Catalogue catalogue;
    const auto available = profiles(error);
    if (std::find(available.begin(), available.end(), family) == available.end()) return true;
    if (!load(family, &catalogue, error)) return false;

    const auto config = state / "local_ic" / "achievement_library.conf";
    std::string configured;
    std::error_code ec;
    if (fs::exists(config, ec) && !read(config, &configured, 4096))
        return fail(error, L"Could not read the configured achievement library.");
    if (ec) return fail(error, L"Could not inspect the configured achievement library.");
    const auto first = configured.find_first_not_of(" \t\r\n");
    configured = first == std::string::npos ? "" : configured.substr(first,
        configured.find_last_not_of(" \t\r\n") - first + 1);
    constexpr const char *managed = "gadget-achievements";
    if (!configured.empty() && configured != managed) {
        auto custom = fs::path(wide(configured));
        if (!custom.is_absolute()) custom = state / "local_ic" / custom;
        if (fs::is_regular_file(custom / fs::path(wide(family)) / "achievements.json", ec))
            return true; // Preserve an explicitly configured authoring library.
        return fail(error, L"The custom achievement library is missing for this game. "
                           L"Remove achievement_library.conf to use Gadget's bundled definitions.");
    }
    if (configured.empty() && fs::is_regular_file(state / "local_ic" /
            "achievement_library" / fs::path(wide(family)) / "achievements.json", ec))
        return true; // An existing state-owned catalogue is also a custom selection.
    if (ec && ec != std::errc::no_such_file_or_directory)
        return fail(error, L"Could not inspect the game's existing achievement catalogue.");

    const auto directory = state / "local_ic" / managed / fs::path(wide(family));
    const auto writeChanged = [&](const fs::path &path, const std::string &bytes) {
        std::string previous;
        return (read(path, &previous, 2 * 1024 * 1024) && previous == bytes) ||
            writeAtomic(path, bytes, error);
    };
    // Comparing every bundled image with its copy on disk costs a resource
    // load and a file read per badge, per game, on every start. The marker
    // records which catalogue the images were provisioned from; while it
    // matches, only the small descriptor and config are re-checked.
    const auto marker = directory / ".provisioned";
    // An atomic download or a legacy import changes the directory stamp.
    // Check both without opening every badge on every launch.
    const auto stamp = [](const fs::path &path) {
        std::error_code ignored;
        const auto changed = fs::last_write_time(path, ignored);
        return ignored ? std::string("-") : std::to_string(changed.time_since_epoch().count());
    };
    const auto cache = insider_artwork::directory(dataRoot_, insider_artwork::Kind::Badges);
    const auto legacy = dataRoot_ / "assets/achievements" / wide(achievementBadgeFamily(family)) / "images";
    const std::string fingerprint = catalogueFingerprint(catalogue) + kBadgeRevision +
        ":" + stamp(cache) + ":" + stamp(legacy) + "\n";
    std::string provisioned;
    const bool imagesCurrent = read(marker, &provisioned, 256) &&
        provisioned == fingerprint &&
        fs::is_regular_file(directory / "achievements.json", ec);
    if (!imagesCurrent) {
        std::map<fs::path, std::string> images;
        for (size_t i = 0; i < entries(catalogue).size(); ++i) {
            const auto *image = entries(catalogue)[i].find("image");
            if (!image || image->isNull()) continue;
            const auto path = directory / "images" / fs::path(wide(text(*image, "file")));
            if (images.count(path)) continue;
            std::string bytes;
            if (!imageBytes(catalogue, i, &bytes) || bytes.size() < 8 ||
                bytes.compare(0, 8, "\x89PNG\r\n\x1a\n", 8) != 0)
                return fail(error, L"A bundled achievement image is missing or invalid.");
            images[path] = std::move(bytes);
        }
        // Make all images available before publishing the descriptor and linking a fresh state.
        for (const auto &[path, bytes] : images)
            if (!writeChanged(path, bytes)) return false;
    }
    auto runtimeDocument = catalogue.document;
    if (!validate(runtimeDocument, error)) return false;
    if (!writeChanged(directory / "achievements.json", json::encode(runtimeDocument) + "\n") ||
        !writeChanged(config, std::string(managed) + "\n"))
        return false;
    // The marker is only a shortcut: if it cannot be written the next start
    // simply compares the images again.
    if (!imagesCurrent) writeAtomic(marker, fingerprint, nullptr);
    return true;
}

bool Library::useForGame(const Catalogue &c, const std::wstring &profile, const fs::path &state, std::wstring *error) const {
    const auto selected = utf8(profile);
    const auto slash = selected.find('/');
    if (state.empty() || slash == std::string::npos || achievementGameFamily(selected.substr(0, slash)) != c.gameId)
        return fail(error, L"Select a table from the same game family first.");
    return writeAtomic(state / "local_ic" / "achievement_library.conf", utf8(root_.wstring()) + "\n", error);
}

bool Library::importSnapshots(const fs::path &snapshots, std::wstring *report, std::wstring *error) const {
    struct Snapshot { std::string captured; json::Value document; };
    std::map<std::string, Snapshot> latest;
    std::error_code ec;
    size_t scanned = 0;
    for (fs::recursive_directory_iterator it(snapshots, fs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec)) {
        if (it->is_symlink(ec)) { it.disable_recursion_pending(); continue; }
        if (!it->is_regular_file(ec) || it->path().extension() != L".json") continue;
        if (++scanned > 2000) return fail(error, L"Select a snapshot folder containing fewer than 2,000 JSON files.");
        std::string bytes, parseError; json::Value doc;
        if (!read(it->path(), &bytes, 4 * 1024 * 1024) || !json::parse(bytes, &doc, &parseError, 4 * 1024 * 1024)) continue;
        const auto *game = doc.find("game"), *pages = doc.find("pages");
        if (!game || !pages || !identifier(text(*game, "code"))) continue;
        const auto code = text(*game, "code"), captured = text(doc, "captured_at");
        if (!latest.count(code) || captured > latest[code].captured) latest[code] = {captured, std::move(doc)};
    }
    if (ec) return fail(error, L"Could not enumerate the selected snapshot folder.");
    if (latest.empty()) return fail(error, L"No Chrome-extension game snapshots were found in that folder.");
    const auto hash = [](const std::string &s) {
        uint64_t value = 14695981039346656037ull;
        for (unsigned char c : s) { value ^= c; value *= 1099511628211ull; }
        std::ostringstream out; out << std::hex << value; return out.str();
    };
    const auto child = [](const json::Value *parent, const char *key) { return parent ? parent->find(key) : nullptr; };
    size_t imported = 0, skipped = 0, total = 0, missing = 0;
    for (const auto &[gameCode, snapshot] : latest) {
        Catalogue catalogue; catalogue.gameId = achievementGameFamily(gameCode);
        for (const auto &family : profiles(nullptr)) {
            Catalogue known;
            if (load(family, &known, nullptr) && text(known.document, "stern_game_code") == gameCode) {
                catalogue.gameId = known.gameId;
                break;
            }
        }
        const auto path = cataloguePath(catalogue);
        if (fs::exists(path, ec)) { ++skipped; continue; } // Explicitly preserve previous imports/user edits.
        json::Value::Array definitions;
        std::set<std::string> seen;
        auto add = [&](const json::Value &record, const std::string &kind) {
            std::string title = text(record, "name");
            const std::string capturedKey = text(record, "key");
            if (title.empty()) {
                title = capturedKey;
                std::replace(title.begin(), title.end(), '_', ' ');
            }
            if (title.empty()) return;
            std::string category = text(record, "category");
            if (category.empty()) category = kind == "collectible" ? "Collectibles" : "Imported achievements";
            const auto id = hash(gameCode + "/" + kind + "/" + category + "/" + title);
            std::string readable = gameCode + "_" + title;
            for (char &c : readable) c = std::isalnum(static_cast<unsigned char>(c)) ? static_cast<char>(std::tolower(static_cast<unsigned char>(c))) : '_';
            while (readable.find("__") != std::string::npos) readable.replace(readable.find("__"), 2, "_");
            if (seen.count(readable)) readable += "_" + id;
            const std::string key = identifier(capturedKey) ? capturedKey : readable;
            if (!seen.insert(key).second) return;
            std::string imageUrl = text(record, "icon_url");
            const auto *icon = record.find("icon");
            if (imageUrl.empty() && icon) imageUrl = text(*icon, "icon_url");
            json::Value image;
            if (!imageUrl.empty()) {
                std::string filename = imageUrl.substr(imageUrl.find_last_of('/') + 1);
                filename = filename.substr(0, filename.find('?'));
                const fs::path downloaded = snapshots / "images" / fs::path(wide(filename));
                if (pngName(filename) && png(downloaded)) {
                    const std::string localName = "reference-" + hash(imageUrl) + ".png";
                    std::string bytes;
                    if (read(downloaded, &bytes, 2 * 1024 * 1024) && writeAtomic(path.parent_path() / "images" / localName, bytes, error))
                        image = json::Value(json::Value::Object{{"file", json::Value(localName)}});
                    else ++missing;
                } else ++missing;
            }
            uint64_t points = 0;
            const auto *capturedPoints = record.find("points");
            if (capturedPoints) capturedPoints->unsignedInteger(&points);
            if (points > 999999999) points = 0;
            json::Value::Object entry{
                {"key", json::Value(key)},
                {"title", json::Value(title)}, {"description", json::Value(text(record, "description"))},
                {"category", json::Value(category)},
                {"points", json::Value(json::Number{std::to_string(points)})}, {"image", std::move(image)}
            };
            // Preserve actual service codes; display names are not game event identifiers.
            const auto capturedCode = text(record, "code");
            if (identifier(capturedCode)) entry.emplace("code", json::Value(capturedCode));
            if (kind == "achievement") {
                for (const char *field : {"objective", "property", "progress_min", "progress_max", "difficulty"})
                    if (const auto *value = record.find(field)) entry.emplace(field, *value);
            }
            definitions.emplace_back(std::move(entry));
        };
        const auto *pages = snapshot.document.find("pages");
        const auto *achievements = child(child(child(pages, "achievements"), "data"), "achievements");
        if (achievements && achievements->isArray()) for (const auto &entry : achievements->array()) add(entry, "achievement");
        std::function<void(const json::Value *)> collectibles = [&](const json::Value *value) {
            if (!value) return;
            if (value->isObject()) {
                if (value->find("key") && (value->find("property") || value->find("prop"))) add(*value, "collectible");
                for (const auto &[key, member] : value->object()) { (void)key; collectibles(&member); }
            } else if (value->isArray()) for (const auto &member : value->array()) collectibles(&member);
        };
        collectibles(child(child(pages, "progress"), "records"));
        if (definitions.empty()) continue; // A game without an official list keeps its working local catalogue.
        const size_t count = definitions.size();
        catalogue.document = json::Value(json::Value::Object{
            {"schema_version", json::Value(json::Number{"1"})}, {"game_id", json::Value(catalogue.gameId)},
            {"stern_game_code", json::Value(gameCode)},
            {"achievements", json::Value(std::move(definitions))}});
        if (!validate(catalogue.document, error) || !writeAtomic(path, json::encode(catalogue.document) + "\n", error)) return false;
        ++imported; total += count;
    }
    if (report) *report = L"Imported " + std::to_wstring(total) + L" definitions in " + std::to_wstring(imported) +
        L" game libraries. " + std::to_wstring(missing) + L" images unavailable; " + std::to_wstring(skipped) + L" existing libraries kept. Entries without completion rules remain visible; the endpoint logs and skips them.";
    if (error) error->clear();
    return true;
}
} // namespace kiki::native::achievements
