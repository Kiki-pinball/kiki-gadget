#define WIN32_LEAN_AND_MEAN
#include "IcPlayerStore.h"

#include "../../../platform/windows/PortableEnvironment.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>

namespace fs = std::filesystem;

namespace kiki::native::ic {
namespace {

bool canonicalUuid(std::string_view value) {
    if (value.size() != 36) return false;
    constexpr std::array<size_t, 4> dashes{8, 13, 18, 23};
    for (size_t index = 0; index < value.size(); ++index) {
        if (std::find(dashes.begin(), dashes.end(), index) != dashes.end()) {
            if (value[index] != '-') return false;
        } else if (!std::isxdigit(static_cast<unsigned char>(value[index]))) {
            return false;
        }
    }
    return true;
}

bool readJsonFile(const fs::path &path, json::Value *value,
                  std::wstring *error) {
    std::ifstream source(path, std::ios::binary);
    if (!source) {
        if (error) *error = L"Could not open " + path.wstring() + L".";
        return false;
    }
    const std::string bytes((std::istreambuf_iterator<char>(source)), {});
    std::string parseError;
    if (!json::parse(bytes, value, &parseError, 4 * 1024 * 1024)) {
        if (error)
            *error = L"Invalid JSON in " + path.wstring() + L": " +
                     wide(parseError);
        return false;
    }
    return true;
}

bool savedDataBelongsTo(const fs::path &path, std::string_view uuid) {
    json::Value saved;
    if (!readJsonFile(path, &saved, nullptr) || !saved.isObject()) return false;
    const json::Value *storedUuid = saved.find("user_uuid");
    return storedUuid && storedUuid->isString() &&
           storedUuid->string() == uuid;
}

bool sameFileBytes(const fs::path &left, const fs::path &right) {
    std::ifstream first(left, std::ios::binary);
    std::ifstream second(right, std::ios::binary);
    if (!first || !second) return false;
    return std::equal(std::istreambuf_iterator<char>(first), {},
                      std::istreambuf_iterator<char>(second), {});
}

bool createUniqueBackup(const fs::path &source, const fs::path &requested,
                        fs::path *actual, std::wstring *error) {
    if (!actual) return false;
    std::error_code failure;
    fs::create_directories(requested.parent_path(), failure);
    if (failure) {
        if (error) *error = L"Could not create the identity backup folder: " +
                            wide(failure.message());
        return false;
    }
    for (unsigned copy = 1; copy < 10000; ++copy) {
        fs::path candidate = requested;
        if (copy > 1) {
            candidate = requested.parent_path() /
                (requested.stem().wstring() + L"-" +
                 std::to_wstring(copy) + requested.extension().wstring());
        }
        failure.clear();
        const bool candidateExists = fs::exists(candidate, failure);
        if (failure) {
            if (error)
                *error = L"Could not inspect the identity backup path: " +
                         wide(failure.message());
            return false;
        }
        if (candidateExists) {
            if (sameFileBytes(source, candidate)) {
                *actual = std::move(candidate);
                return true;
            }
            continue;
        }
        if (CopyFileW(source.c_str(), candidate.c_str(), TRUE)) {
            *actual = std::move(candidate);
            return true;
        }
        const DWORD code = GetLastError();
        if (code == ERROR_FILE_EXISTS || code == ERROR_ALREADY_EXISTS)
            continue;
        if (error)
            *error = L"Could not back up " + source.wstring() + L": " +
                     windowsError(code);
        return false;
    }
    if (error) *error = L"Could not choose a unique identity backup name.";
    return false;
}

bool writeTextAtomically(const fs::path &path, std::string_view bytes,
                         std::wstring *error) {
    const fs::path temporary = path.wstring() + L".tmp";
    HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr,
                              CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        if (error) *error = L"Could not stage " + path.wstring() + L".";
        return false;
    }
    DWORD written = 0;
    const bool complete = bytes.size() <= MAXDWORD &&
        WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()),
                  &written, nullptr) && written == bytes.size() &&
        FlushFileBuffers(file);
    CloseHandle(file);
    if (!complete || !MoveFileExW(
            temporary.c_str(), path.c_str(),
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        const DWORD code = GetLastError();
        DeleteFileW(temporary.c_str());
        if (error) *error = L"Could not update " + path.wstring() + L": " +
                            windowsError(code);
        return false;
    }
    return true;
}

struct RosterRewrite {
    fs::path path;
    fs::path backup;
    std::string bytes;
};

bool prepareRosterRewrites(
    const std::vector<std::wstring> &statePaths,
    const std::vector<SavedIdentityRecovery> &recoveries,
    std::vector<RosterRewrite> *rewrites, std::wstring *error) {
    rewrites->clear();
    std::map<std::string, std::string> replacements;
    for (const auto &recovery : recoveries)
        replacements[recovery.currentUuid] = recovery.savedUuid;

    std::set<std::wstring> seen;
    for (const std::wstring &statePath : statePaths) {
        if (statePath.empty()) continue;
        const fs::path localIc = fs::path(statePath).lexically_normal() /
                                 L"local_ic";
        if (!seen.insert(localIc.wstring()).second) continue;
        const fs::path rosterPath = localIc / L"home_team_members.json";
        std::error_code failure;
        if (!fs::is_regular_file(rosterPath, failure)) continue;

        json::Value root;
        if (!readJsonFile(rosterPath, &root, error)) return false;
        const json::Value *source = root.isArray()
            ? &root : (root.isObject() ? root.find("user_uuids") : nullptr);
        if (!source || !source->isArray()) {
            if (error)
                *error = L"Home Team members have an unsupported format in " +
                         rosterPath.wstring() + L".";
            return false;
        }

        bool changed = false;
        std::set<std::string> emitted;
        json::Value::Array members;
        for (const json::Value &entry : source->array()) {
            if (!entry.isString() || !canonicalUuid(entry.string())) {
                if (error)
                    *error = L"Home Team members contain an invalid UUID in " +
                             rosterPath.wstring() + L".";
                return false;
            }
            std::string uuid = entry.string();
            const auto replacement = replacements.find(uuid);
            if (replacement != replacements.end()) {
                uuid = replacement->second;
                changed = true;
            }
            if (emitted.insert(uuid).second)
                members.emplace_back(std::move(uuid));
            else
                changed = true;
        }
        if (!changed) continue;

        json::Value updated;
        if (root.isArray()) {
            updated = json::Value(std::move(members));
        } else {
            json::Value::Object object = root.object();
            object["user_uuids"] = json::Value(std::move(members));
            updated = json::Value(std::move(object));
        }
        RosterRewrite rewrite;
        rewrite.path = rosterPath;
        rewrite.bytes = json::encode(updated) + "\n";
        rewrites->push_back(std::move(rewrite));
    }
    return true;
}

void restoreRosters(const std::vector<RosterRewrite> &rewrites,
                    size_t written) {
    for (size_t index = 0; index < written; ++index)
        CopyFileW(rewrites[index].backup.c_str(),
                  rewrites[index].path.c_str(), FALSE);
}

}  // namespace

std::string Player::text(std::string_view key) const {
    const auto found = fields.find(key);
    return found != fields.end() && found->second.isString()
        ? found->second.string() : std::string();
}

void Player::setText(std::string key, std::string value) {
    fields[std::move(key)] = json::Value(std::move(value));
}

bool PlayerStore::load(const std::wstring &path, std::wstring *error) {
    players_.clear();
    activePlayerId_.clear();
    std::ifstream source(fs::path(path), std::ios::binary);
    if (!source) {
        if (GetLastError() == ERROR_FILE_NOT_FOUND || !fs::exists(path)) {
            if (error) error->clear();
            return true;
        }
        if (error) *error = L"Could not open the IC player file.";
        return false;
    }
    const std::string bytes((std::istreambuf_iterator<char>(source)), {});
    json::Value root;
    std::string parseError;
    if (!json::parse(bytes, &root, &parseError, 2 * 1024 * 1024)) {
        if (error) *error = L"Invalid IC player JSON: " + wide(parseError);
        return false;
    }
    return loadDocument(root, error);
}

bool PlayerStore::loadDocument(const json::Value &root, std::wstring *error) {
    players_.clear();
    activePlayerId_.clear();
    const json::Value *array = root.isArray() ? &root : root.find("players");
    if (!array || !array->isArray()) {
        if (error) *error = L"IC player data must be an array or a players object.";
        return false;
    }
    for (const json::Value &value : array->array()) {
        if (!value.isObject()) {
            if (error) *error = L"Every IC player record must be an object.";
            players_.clear();
            return false;
        }
        Player player{value.object()};
        if (player.text("id").empty()) {
            if (error) *error = L"Every IC player record needs an id.";
            players_.clear();
            return false;
        }
        players_.push_back(std::move(player));
    }
    if (root.isObject()) {
        const json::Value *active = root.find("active_player_id");
        if (active && active->isString()) activePlayerId_ = active->string();
    }
    if (!activePlayer() && !players_.empty())
        activePlayerId_ = players_.front().text("id");
    if (error) error->clear();
    return true;
}

json::Value PlayerStore::document() const {
    json::Value::Array encodedPlayers;
    for (const Player &player : players_)
        encodedPlayers.emplace_back(player.fields);
    json::Value::Object document;
    document.emplace("schema", json::Value(json::Number{"1"}));
    document.emplace("active_player_id", json::Value(activePlayerId_));
    document.emplace("players", json::Value(std::move(encodedPlayers)));
    return json::Value(std::move(document));
}

bool PlayerStore::save(const std::wstring &path, std::wstring *error) const {
    const std::string bytes = json::encode(document()) + "\n";
    const fs::path target(path);
    std::error_code failure;
    fs::create_directories(target.parent_path(), failure);
    if (failure) {
        if (error) *error = L"Could not create the IC data directory: " +
                            wide(failure.message());
        return false;
    }
    const std::wstring temporary = path + L".tmp";
    HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr,
                              CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        if (error) *error = L"Could not create the temporary IC player file.";
        return false;
    }
    DWORD written = 0;
    const bool complete = WriteFile(file, bytes.data(),
                                    static_cast<DWORD>(bytes.size()), &written,
                                    nullptr) && written == bytes.size() &&
                          FlushFileBuffers(file);
    CloseHandle(file);
    if (!complete || !MoveFileExW(
            temporary.c_str(), path.c_str(),
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        const DWORD code = GetLastError();
        DeleteFileW(temporary.c_str());
        if (error) *error = L"Could not save IC players atomically: " +
                            windowsError(code);
        return false;
    }
    if (error) error->clear();
    return true;
}

Player &PlayerStore::add(std::string id, std::string label) {
    Player player;
    player.setText("id", std::move(id));
    player.setText("label", std::move(label));
    for (const char *field : {"stern_token_id", "location_id", "user_uuid",
                              "display_name", "username", "account_hash",
                              "background_color_rgb", "avatar", "authorized",
                              "code",
                              "machine_uuid", "achievement_count",
                              "persistent_keys", "response_path"})
        player.setText(field, "");
    players_.push_back(std::move(player));
    if (activePlayerId_.empty()) activePlayerId_ = players_.back().text("id");
    return players_.back();
}

bool PlayerStore::remove(std::string_view id) {
    const auto found = std::find_if(players_.begin(), players_.end(),
        [&](const Player &player) { return player.text("id") == id; });
    if (found == players_.end()) return false;
    const bool removedActive = found->text("id") == activePlayerId_;
    players_.erase(found);
    if (removedActive)
        activePlayerId_ = players_.empty() ? std::string()
                                          : players_.front().text("id");
    return true;
}

Player *PlayerStore::find(std::string_view id) {
    const auto found = std::find_if(players_.begin(), players_.end(),
        [&](const Player &player) { return player.text("id") == id; });
    return found == players_.end() ? nullptr : &*found;
}

const Player *PlayerStore::activePlayer() const {
    const auto found = std::find_if(players_.begin(), players_.end(),
        [&](const Player &player) {
            return player.text("id") == activePlayerId_;
        });
    return found == players_.end() ? nullptr : &*found;
}

bool PlayerStore::setActivePlayer(std::string_view id) {
    if (!find(id)) return false;
    activePlayerId_ = id;
    return true;
}

bool findSavedIdentityRecoveries(
    const PlayerStore &store, const std::wstring &statePath,
    std::vector<SavedIdentityRecovery> *recoveries, std::wstring *error) {
    return findSavedIdentityRecoveries(
        store, std::vector<std::wstring>{statePath}, recoveries, error);
}

bool findSavedIdentityRecoveries(
    const PlayerStore &store, const std::vector<std::wstring> &statePaths,
    std::vector<SavedIdentityRecovery> *recoveries, std::wstring *error) {
    if (!recoveries) {
        if (error) *error = L"Saved identity recovery has no destination.";
        return false;
    }
    recoveries->clear();
    if (statePaths.empty() || store.players().empty()) {
        if (error) error->clear();
        return true;
    }

    struct SavedPlayer {
        std::string uuid;
        std::string name;
        fs::path data;
    };
    std::vector<fs::path> localIcDirectories;
    std::vector<SavedPlayer> saved;
    std::set<std::wstring> seenStatePaths;
    for (const std::wstring &statePath : statePaths) {
        if (statePath.empty()) continue;
        const fs::path normalized = fs::path(statePath).lexically_normal();
        if (!seenStatePaths.insert(normalized.wstring()).second) continue;
        const fs::path localIc = normalized / L"local_ic";
        localIcDirectories.push_back(localIc);
        const fs::path profilePath = localIc / L"profile.json";
        std::error_code failure;
        if (!fs::is_regular_file(profilePath, failure)) continue;
        json::Value profile;
        if (!readJsonFile(profilePath, &profile, error)) return false;
        const json::Value *savedPlayers = profile.isObject()
            ? profile.find("players") : nullptr;
        if (!savedPlayers || !savedPlayers->isArray()) continue;
        for (const json::Value &entry : savedPlayers->array()) {
            if (!entry.isObject()) continue;
            const json::Value *uuidValue = entry.find("user_uuid");
            const json::Value *nameValue = entry.find("display_name");
            const std::string uuid = uuidValue && uuidValue->isString()
                ? uuidValue->string() : std::string();
            const std::string name = nameValue && nameValue->isString()
                ? nameValue->string() : std::string();
            if (!canonicalUuid(uuid)) continue;
            const fs::path data = localIc / L"player_data" /
                (wide(uuid) + L".json");
            failure.clear();
            if (fs::is_regular_file(data, failure) &&
                savedDataBelongsTo(data, uuid))
                saved.push_back({uuid, name, data});
        }
    }
    if (saved.empty()) {
        if (error) error->clear();
        return true;
    }

    std::set<std::string> configuredUuids;
    std::map<std::string, size_t> displayNameCounts;
    for (const Player &player : store.players()) {
        const std::string uuid = player.text("user_uuid");
        if (!uuid.empty()) configuredUuids.insert(uuid);
        const std::string name = identityOf(player).name;
        if (!name.empty()) ++displayNameCounts[name];
    }
    std::set<std::string> plannedUuids;
    for (const Player &player : store.players()) {
        const Identity current = identityOf(player);
        if (current.name.empty()) continue;
        bool currentDataExists = false;
        for (const fs::path &localIc : localIcDirectories) {
            const fs::path currentData = localIc / L"player_data" /
                (wide(current.uuid) + L".json");
            std::error_code failure;
            if (!current.uuid.empty() &&
                fs::is_regular_file(currentData, failure)) {
                currentDataExists = true;
                break;
            }
        }
        if (currentDataExists) continue;

        std::vector<std::pair<std::string, fs::path>> candidates;
        for (const SavedPlayer &entry : saved) {
            if (entry.uuid == current.uuid ||
                configuredUuids.count(entry.uuid) ||
                plannedUuids.count(entry.uuid))
                continue;
            if (entry.name == current.name &&
                displayNameCounts[entry.name] == 1)
                candidates.push_back({entry.uuid, entry.data});
        }
        /* Very early builds often stored only "Player 1". With exactly one
         * Gadget player and one saved identity there is still no competing
         * identity to confuse, so that single legacy record is recoverable. */
        if (candidates.empty() && store.players().size() == 1) {
            for (const SavedPlayer &entry : saved) {
                if (entry.uuid == current.uuid ||
                    configuredUuids.count(entry.uuid) ||
                    plannedUuids.count(entry.uuid))
                    continue;
                candidates.push_back({entry.uuid, entry.data});
            }
        }
        std::sort(candidates.begin(), candidates.end(),
                  [](const auto &left, const auto &right) {
                      return left.first < right.first;
                  });
        candidates.erase(
            std::unique(candidates.begin(), candidates.end(),
                        [](const auto &left, const auto &right) {
                            return left.first == right.first;
                        }),
            candidates.end());
        if (candidates.size() != 1) continue;
        recoveries->push_back({player.text("id"), current.name,
                               current.uuid, candidates.front().first,
                               candidates.front().second.wstring()});
        plannedUuids.insert(candidates.front().first);
    }
    if (error) error->clear();
    return true;
}

bool applySavedIdentityRecoveries(
    PlayerStore *store, const std::wstring &playerStorePath,
    const std::wstring &backupPath,
    const std::vector<std::wstring> &statePaths,
    const std::vector<SavedIdentityRecovery> &recoveries,
    std::wstring *actualBackupPath,
    std::wstring *error) {
    if (!store || playerStorePath.empty() || backupPath.empty()) {
        if (error) *error = L"Saved identity recovery is incomplete.";
        return false;
    }
    if (recoveries.empty()) {
        if (error) error->clear();
        return true;
    }
    std::vector<RosterRewrite> rosterRewrites;
    if (!prepareRosterRewrites(
            statePaths, recoveries, &rosterRewrites, error))
        return false;

    fs::path playerBackup;
    if (!createUniqueBackup(playerStorePath, backupPath,
                            &playerBackup, error))
        return false;
    for (RosterRewrite &rewrite : rosterRewrites) {
        const fs::path requested = rewrite.path.parent_path() /
            L"home_team_members-before-identity-recovery.json";
        if (!createUniqueBackup(
                rewrite.path, requested, &rewrite.backup, error))
            return false;
    }

    size_t writtenRosters = 0;
    for (const RosterRewrite &rewrite : rosterRewrites) {
        if (!writeTextAtomically(rewrite.path, rewrite.bytes, error)) {
            restoreRosters(rosterRewrites, writtenRosters);
            return false;
        }
        ++writtenRosters;
    }

    std::vector<std::pair<Player *, std::string>> originals;
    originals.reserve(recoveries.size());
    for (const SavedIdentityRecovery &recovery : recoveries) {
        Player *player = store->find(recovery.playerId);
        if (!player || player->text("user_uuid") != recovery.currentUuid) {
            for (auto &[changed, uuid] : originals)
                changed->setText("user_uuid", std::move(uuid));
            restoreRosters(rosterRewrites, writtenRosters);
            if (error)
                *error = L"The player identity changed before recovery could finish.";
            return false;
        }
        originals.push_back({player, player->text("user_uuid")});
        player->setText("user_uuid", recovery.savedUuid);
    }
    if (!store->save(playerStorePath, error)) {
        for (auto &[player, uuid] : originals)
            player->setText("user_uuid", std::move(uuid));
        restoreRosters(rosterRewrites, writtenRosters);
        return false;
    }
    if (actualBackupPath) *actualBackupPath = playerBackup.wstring();
    if (error) error->clear();
    return true;
}

Identity identityOf(const Player &player) {
    Identity identity;
    identity.uuid = player.text("user_uuid");
    identity.name = player.text("display_name");
    if (identity.name.empty()) identity.name = player.text("label");
    identity.avatar = player.text("avatar");
    identity.color = player.text("background_color_rgb");
    identity.loginCode = player.text("code");
    return identity;
}

bool setPlayerInitials(Player *player, std::string initials) {
    if (!player || initials.size() > 3) return false;
    for (char &c : initials) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) return false;
    }
    player->setText("initials", std::move(initials));
    return true;
}

void updateEditableProfile(Player *player, std::string displayName,
                           std::string avatar) {
    if (!player) return;
    player->setText("display_name", displayName);
    player->setText("label", std::move(displayName));
    player->setText("avatar", std::move(avatar));
}

Identity activePlayerIdentity(const PortablePaths &paths) {
    PlayerStore store;
    const std::wstring path = joinPath(
        paths.configDirectory, L"insider-connected-players.json");
    if (!store.load(path, nullptr)) return {};
    const Player *player = store.activePlayer();
    return player ? identityOf(*player) : Identity{};
}

}  // namespace kiki::native::ic
