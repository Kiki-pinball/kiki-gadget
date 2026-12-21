#define NOMINMAX
#include "PlayerRecovery.h"
#include "IcPlayerIdentity.h"
#include "../../../platform/windows/PortableEnvironment.h"
#include "../../../core/ProductEdition.h"
#include <tlhelp32.h>
#include <algorithm>
#include <fstream>
#include <map>
#include <cctype>
#include <cwctype>

namespace kiki::native::ic::recovery {
namespace fs = std::filesystem;
namespace {
bool fail(std::wstring *error, const std::wstring &message) {
    if (error) *error = message;
    return false;
}
bool uuidValid(const std::string &uuid) {
    if (uuid.size() != 36) return false;
    for (size_t i = 0; i < uuid.size(); ++i) {
        if (i == 8 || i == 13 || i == 18 || i == 23) { if (uuid[i] != '-') return false; }
        else if (!std::isxdigit(static_cast<unsigned char>(uuid[i]))) return false;
    }
    return true;
}
std::string text(const json::Value &value, const char *key) {
    const auto *field = value.find(key);
    return field && field->isString() ? field->string() : std::string();
}
bool ordinary(const fs::path &path, std::wstring *error) {
    std::error_code ec;
    auto part = fs::absolute(path, ec).lexically_normal();
    if (ec || path.empty()) return fail(error, L"The recovery path is invalid.");
    while (!part.empty()) {
        const auto attributes = GetFileAttributesW(part.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT))
            return fail(error, L"Select the original folder instead of a redirected path: " + part.wstring());
        if (attributes == INVALID_FILE_ATTRIBUTES && GetLastError() != ERROR_FILE_NOT_FOUND && GetLastError() != ERROR_PATH_NOT_FOUND)
            return fail(error, L"Could not inspect " + part.wstring());
        const auto parent = part.parent_path();
        if (parent == part) break;
        part = parent;
    }
    return true;
}
bool read(const fs::path &path, std::string *bytes, json::Value *document, std::wstring *error) {
    if (!ordinary(path, error)) return false;
    std::error_code ec;
    const auto size = fs::file_size(path, ec);
    if (ec || size > 4 * 1024 * 1024) return fail(error, L"Cannot read recovery data (missing or too large): " + path.wstring());
    std::ifstream input(path, std::ios::binary);
    if (!input) return fail(error, L"Cannot open " + path.wstring());
    bytes->assign(std::istreambuf_iterator<char>(input), {});
    if (input.bad() || !json::parse(*bytes, document, nullptr, 4 * 1024 * 1024))
        return fail(error, L"Invalid JSON in " + path.wstring());
    return true;
}
bool players(const json::Value &root, json::Value::Array *result, std::wstring *error) {
    const auto *array = root.isArray() ? &root : root.find("players");
    if (!array || !array->isArray()) return fail(error, L"The player file has no players array.");
    std::set<std::string> ids, uuids;
    for (const auto &entry : array->array()) {
        const auto id = text(entry, "id"), uuid = text(entry, "user_uuid");
        auto folded = uuid;
        std::transform(folded.begin(), folded.end(), folded.begin(), [](unsigned char c) { return std::tolower(c); });
        if (id.empty() || !uuidValid(uuid) || !ids.insert(id).second || !uuids.insert(folded).second)
            return fail(error, L"A player has a missing or duplicate identity. Its file was preserved.");
    }
    *result = array->array();
    return true;
}
bool pathExists(const fs::path &path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }
std::string playerName(const json::Value &record) {
    auto name = text(record, "display_name");
    return name.empty() ? text(record, "label") : name;
}
}  // namespace

static bool commitRoster(const fs::path &store, const std::string &original, bool existed,
                         json::Value::Object document, fs::path *backup, std::wstring *error) {
    json::Value::Array checked;
    if (!players(json::Value(document), &checked, error)) return false;
    const auto bytes = json::encode(json::Value(std::move(document))) + "\n";
    if (bytes.size() > 2 * 1024 * 1024) return fail(error, L"The recovered player file would exceed Gadget's size limit.");

    if (pathExists(store) != existed) return fail(error, L"The player file changed. Scan again.");
    if (existed) {
        std::string now; json::Value ignored;
        if (!read(store, &now, &ignored, error)) return false;
        if (now != original) return fail(error, L"The player file changed. Scan again.");
    }
    std::error_code ec;
    fs::create_directories(store.parent_path(), ec);
    if (ec) return fail(error, L"Could not create the player folder.");
    LocalIdentity nonce;
    if (!generateLocalIdentity(&nonce, error)) return false;
    auto temporary = store; temporary += L".recovery-" + wide(nonce.userUuid) + L".tmp";
    auto saved = store; saved += L".before-recovery-" + wide(nonce.userUuid) + L".bak";
    HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return fail(error, L"Could not prepare the recovered player file.");
    DWORD written = 0;
    bool ok = WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) && written == bytes.size() && FlushFileBuffers(file);
    CloseHandle(file);
    if (ok) ok = existed ? ReplaceFileW(store.c_str(), temporary.c_str(), saved.c_str(), 0, nullptr, nullptr) != FALSE
                         : MoveFileExW(temporary.c_str(), store.c_str(), MOVEFILE_WRITE_THROUGH) != FALSE;
    if (!ok) {
        DeleteFileW(temporary.c_str());
        return fail(error, L"Could not finish recovery. Your previous player file or its backup is retained at " + saved.wstring());
    }
    if (backup && existed) *backup = saved;
    if (error) error->clear();
    return true;
}

bool loadPortable(const json::Value &settings, PlayerStore &store, std::wstring *error) {
    const auto *version = settings.find("schemaVersion");
    const auto *section = settings.find("insiderConnected");
    const auto *schema = section ? section->find("schema") : nullptr;
    if (!version || !version->isNumber() || version->numberToken() != "1" ||
        !schema || !schema->isNumber() || schema->numberToken() != "1")
        return fail(error, L"Choose Lite settings with a supported IC player section.");
    json::Value::Array roster;
    PlayerStore incoming;
    if (!players(*section, &roster, error) || !incoming.loadDocument(*section, error)) return false;
    std::set<std::string> codes;
    for (auto &player : incoming.players()) {
        const auto id = identityOf(player);
        if (id.name.empty() || id.name.size() >= 128 || id.name.find_first_of("\r\n\0", 0, 3) != std::string::npos ||
            id.uuid == "00000000-0000-0000-0000-000000000000" ||
            id.loginCode.size() != 9 || id.loginCode.find_first_not_of("0123456789") != std::string::npos ||
            !codes.insert(id.loginCode).second || !setPlayerInitials(&player, player.text("initials")))
            return fail(error, L"Invalid or duplicate Lite player details. Nothing was changed.");
    }
    store = std::move(incoming);
    return true;
}

bool readPortable(const fs::path &file, PlayerStore &store, std::wstring *error) {
    std::string bytes;
    json::Value settings;
    return read(file, &bytes, &settings, error) && loadPortable(settings, store, error);
}

bool importPlayer(const Player &source, bool replace, const fs::path &destination,
                  fs::path *backup, std::wstring *error) {
    if (backup) backup->clear();
    if (!ordinary(destination, error)) return false;
    std::string original;
    const bool existed = pathExists(destination);
    json::Value root(json::Value::Object{{"players", json::Value(json::Value::Array{})}});
    if (existed && !read(destination, &original, &root, error)) return false;
    json::Value::Array roster;
    if (!players(root, &roster, error)) return false;
    const auto identity = identityOf(source);
    auto match = roster.end();
    for (auto it = roster.begin(); it != roster.end(); ++it) {
        if (!_stricmp(text(*it, "user_uuid").c_str(), identity.uuid.c_str())) match = it;
        else if (text(*it, "code") == identity.loginCode || text(*it, "scan_code") == identity.loginCode)
            return fail(error, L"Another player uses this login code. Nothing was changed.");
    }
    if ((match != roster.end()) != replace)
        return fail(error, L"The player list changed. Review the import again.");
    // Only presentation and local login fields travel. Preserve Gadget-only fields.
    Player target;
    if (replace) target.fields = match->object();
    else {
        target.setText("id", "lite-" + identity.uuid);
        target.setText("user_uuid", identity.uuid);
    }
    updateEditableProfile(&target, identity.name, identity.avatar);
    target.setText("background_color_rgb", identity.color);
    target.setText("code", identity.loginCode);
    if (!setPlayerInitials(&target, source.text("initials"))) return fail(error, L"Invalid initials.");
    auto document = root.isObject() ? root.object() : json::Value::Object{};
    if (replace) *match = json::Value(target.fields);
    else roster.emplace_back(target.fields);
    if (text(root, "active_player_id").empty())
        document["active_player_id"] = json::Value(text(roster.front(), "id"));
    document["schema"] = json::Value(json::Number{"1"});
    document["players"] = json::Value(std::move(roster));
    return commitRoster(destination, original, existed, document, backup, error);
}

Scan scan(const fs::path &root, const std::atomic<bool> &cancel) {
    Scan result;
    if (!ordinary(root, &result.error)) return result;
    std::error_code ec;
    if (!fs::is_directory(root, ec) || root.lexically_normal() == root.root_path()) {
        result.error = L"Select an existing table, library, or old Gadget data folder, not a whole drive.";
        return result;
    }
    std::map<std::string, Candidate> found;
    std::vector<fs::path> pending{root};
    size_t visited = 0;
    while (!pending.empty() && !cancel.load()) {
        const auto directory = pending.back(); pending.pop_back();
        if (++visited > 20000) { result.error = L"Choose a smaller folder, such as the original table folder."; break; }
        fs::directory_iterator it(directory, ec), end;
        if (ec) { result.warnings.push_back(L"Cannot inspect " + directory.wstring()); ec.clear(); continue; }
        for (; it != end && !cancel.load(); it.increment(ec)) {
            if (ec) break;
            const auto path = it->path();
            const auto attributes = GetFileAttributesW(path.c_str());
            if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) continue;
            auto name = path.filename().wstring();
            std::transform(name.begin(), name.end(), name.begin(), [](wchar_t c) { return std::towlower(c); });
            if (attributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (name != L"images" && name != L"cache" && name != L"artwork" && name != L".git" && name != L".claude" && name != L"node_modules")
                    pending.push_back(path);
                continue;
            }
            const bool store = name == L"insider-connected-players.json";
            const bool save = path.extension() == L".json" && path.parent_path().filename() == L"player_data" &&
                path.parent_path().parent_path().filename() == L"local_ic";
            if (!store && !save) continue;
            std::string bytes; json::Value document; std::wstring problem;
            if (!read(path, &bytes, &document, &problem)) { result.warnings.push_back(problem); continue; }
            json::Value::Array records;
            if (store) {
                if (!players(document, &records, &problem)) { result.warnings.push_back(path.wstring() + L": " + problem); continue; }
            } else {
                const auto uuid = text(document, "user_uuid");
                if (!uuidValid(uuid) || wide(uuid) != path.stem()) {
                    result.warnings.push_back(L"Save filename and player identity disagree: " + path.wstring()); continue;
                }
                records.push_back(document);
            }
            for (const auto &record : records) {
                const auto uuid = text(record, "user_uuid");
                auto &candidate = found[uuid]; candidate.uuid = uuid;
                if (store) {
                    candidate.playerStores.push_back(path);
                    if (candidate.name.empty()) candidate.name = playerName(record);
                } else {
                    candidate.saves.push_back(path);
                    const auto profile = path.parent_path().parent_path() / L"profile.json";
                    json::Value profileValue;
                    if (candidate.name.empty() && pathExists(profile) && read(profile, &bytes, &profileValue, nullptr)) {
                        const auto *list = profileValue.find("players");
                        if (list && list->isArray()) for (const auto &player : list->array())
                            if (text(player, "user_uuid") == uuid) candidate.name = playerName(player);
                    }
                }
            }
        }
        if (ec) { result.warnings.push_back(L"Incomplete scan of " + directory.wstring()); ec.clear(); }
    }
    if (cancel.load()) result.error = L"Recovery scan cancelled. Nothing was changed.";
    if (result.error.empty()) for (auto &[uuid, candidate] : found) result.candidates.push_back(std::move(candidate));
    return result;
}

bool writersStopped(std::wstring *error) {
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return fail(error, L"Could not check running games. Please retry.");
    PROCESSENTRY32W entry{}; entry.dwSize = sizeof(entry);
    bool stopped = true;
    if (!Process32FirstW(snapshot, &entry)) { CloseHandle(snapshot); return fail(error, L"Could not inspect running applications."); }
    do {
        std::wstring name(entry.szExeFile);
        std::transform(name.begin(), name.end(), name.begin(), [](wchar_t c) { return std::towlower(c); });
        if (entry.th32ProcessID != GetCurrentProcessId() &&
            (!_wcsicmp(name.c_str(), kiki::product::edition.wideApplication) || name == L"kiki.exe" || name.rfind(L"vpinball", 0) == 0)) { stopped = false; break; }
    } while (Process32NextW(snapshot, &entry));
    CloseHandle(snapshot);
    return stopped || fail(error, L"Close Visual Pinball and other Gadget copies before restoring a player.");
}

bool restore(const Candidate &candidate, const fs::path &store, const std::string &name,
             fs::path *backup, std::wstring *error,
             const std::function<bool(std::wstring *)> &checkWriters) {
    if (backup) backup->clear();
    if (!uuidValid(candidate.uuid) || (candidate.saves.empty() && candidate.playerStores.empty()))
        return fail(error, L"Select a saved player before restoring.");
    if (!checkWriters(error) || !ordinary(store, error)) return false;
    const bool existed = pathExists(store);
    std::string original;
    json::Value root(json::Value::Object{{"schema", json::Value(json::Number{"1"})}, {"players", json::Value(json::Value::Array{})}});
    if (existed && !read(store, &original, &root, error)) return false;
    json::Value::Array roster;
    if (!players(root, &roster, error)) return false;
    for (const auto &save : candidate.saves) {
        std::string bytes; json::Value evidence;
        if (!read(save, &bytes, &evidence, error)) return false;
        if (text(evidence, "user_uuid") != candidate.uuid || save.stem() != wide(candidate.uuid))
            return fail(error, L"Saved player evidence changed. Scan the folder again.");
    }
    auto current = std::find_if(roster.begin(), roster.end(), [&](const auto &player) { return text(player, "user_uuid") == candidate.uuid; });
    std::string active;
    if (current != roster.end()) active = text(*current, "id");
    else {
        if (name.empty()) return fail(error, L"Enter a name for the recovered player.");
        json::Value::Object fields;
        if (candidate.playerStores.size() == 1) {
            std::string bytes; json::Value source; json::Value::Array oldPlayers;
            if (!read(candidate.playerStores.front(), &bytes, &source, error) || !players(source, &oldPlayers, error)) return false;
            const auto old = std::find_if(oldPlayers.begin(), oldPlayers.end(), [&](const auto &player) { return text(player, "user_uuid") == candidate.uuid; });
            if (old == oldPlayers.end()) return fail(error, L"The old player file changed. Scan again.");
            fields = old->object();
        } else if (candidate.saves.empty()) return fail(error, L"Several old player files match. Select one old Gadget data folder and scan again.");
        LocalIdentity generated;
        do {
            if (!generateLocalIdentity(&generated, error)) return false;
        } while (std::any_of(roster.begin(), roster.end(), [&](const auto &player) { return text(player, "code") == generated.loginCode; }));
        active = "recovered-" + generated.userUuid;
        fields["id"] = json::Value(active);
        fields["user_uuid"] = json::Value(candidate.uuid);
        fields["display_name"] = fields["label"] = json::Value(name);
        const auto savedCode = text(json::Value(fields), "code");
        if (savedCode.size() != 9 || savedCode.find_first_not_of("0123456789") != std::string::npos ||
            std::any_of(roster.begin(), roster.end(), [&](const auto &player) { return text(player, "code") == savedCode; }))
            fields["code"] = json::Value(generated.loginCode);
        roster.emplace_back(std::move(fields));
    }
    auto document = root.isObject() ? root.object() : json::Value::Object{};
    document["players"] = json::Value(std::move(roster));
    document["active_player_id"] = json::Value(active);
    return checkWriters(error) && commitRoster(store, original, existed, document, backup, error);
}
}  // namespace kiki::native::ic::recovery
