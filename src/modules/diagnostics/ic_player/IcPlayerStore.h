#pragma once

#include "../../../core/Json.h"

#include <string>
#include <string_view>
#include <vector>

namespace kiki::native {
struct PortablePaths;
}

namespace kiki::native::ic {

struct Player {
    json::Value::Object fields;

    std::string text(std::string_view key) const;
    void setText(std::string key, std::string value);
};

/* Older Gadget builds could generate a new UUID without reconciling the
 * identity already stored by a game's local IC service. A recovery is safe
 * only when the current UUID has no saved data and one unambiguous older UUID
 * owns data for the same player (or is the sole saved identity for the sole
 * Gadget player). */
struct SavedIdentityRecovery {
    std::string playerId;
    std::string displayName;
    std::string currentUuid;
    std::string savedUuid;
    std::wstring playerDataPath;
};

class PlayerStore {
public:
    bool loadDocument(const json::Value &root, std::wstring *error = nullptr);
    json::Value document() const;
    bool load(const std::wstring &path, std::wstring *error = nullptr);
    bool save(const std::wstring &path, std::wstring *error = nullptr) const;

    const std::vector<Player> &players() const { return players_; }
    std::vector<Player> &players() { return players_; }
    Player &add(std::string id, std::string label);
    bool remove(std::string_view id);
    Player *find(std::string_view id);
    const Player *activePlayer() const;
    const std::string &activePlayerId() const { return activePlayerId_; }
    bool setActivePlayer(std::string_view id);

private:
    std::vector<Player> players_;
    std::string activePlayerId_;
};

bool findSavedIdentityRecoveries(
    const PlayerStore &store, const std::wstring &statePath,
    std::vector<SavedIdentityRecovery> *recoveries,
    std::wstring *error = nullptr);
bool findSavedIdentityRecoveries(
    const PlayerStore &store, const std::vector<std::wstring> &statePaths,
    std::vector<SavedIdentityRecovery> *recoveries,
    std::wstring *error = nullptr);
bool applySavedIdentityRecoveries(
    PlayerStore *store, const std::wstring &playerStorePath,
    const std::wstring &backupPath,
    const std::vector<std::wstring> &statePaths,
    const std::vector<SavedIdentityRecovery> &recoveries,
    std::wstring *actualBackupPath = nullptr,
    std::wstring *error = nullptr);

/* What the runtime needs to present a player: the UUID it authenticates,
 * the name the game shows, the Insider avatar and badge color the login
 * strip paints, and the nine-digit login code a QR scan carries. The name
 * falls back to the list label; avatar and color may be empty (the runtime
 * then falls back to its defaults). */
struct Identity {
    std::string uuid;
    std::string name;
    std::string avatar;
    std::string color;
    std::string loginCode;
};

Identity identityOf(const Player &player);
// Empty means use the runtime default; otherwise one to three letters or digits.
bool setPlayerInitials(Player *player, std::string initials);
/* Existing-player editing deliberately exposes these presentation
 * fields. Identity, login, color, and provider data remain untouched. */
void updateEditableProfile(Player *player, std::string displayName,
                           std::string avatar);
Identity activePlayerIdentity(const PortablePaths &paths);

}  // namespace kiki::native::ic
