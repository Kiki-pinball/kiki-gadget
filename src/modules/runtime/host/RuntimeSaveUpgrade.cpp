#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "RuntimeHostDetail.h"
#include "RuntimeSaveUpgrade.h"
#include "core/Json.h"
#include <bcrypt.h>

#include <algorithm>
#include <chrono>
#include <ctime>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <functional>
#include <stdexcept>
#include <memory>

namespace kiki::native::detail {
namespace {
namespace fs = std::filesystem;

// Decimal strings avoid overflow and compare 1.10 after 1.9. This orders
// releases only; the guest, not Gadget, decides save-format compatibility.
std::vector<std::string> versionParts(const std::string &text) {
    std::vector<std::string> parts;
    size_t start = 0;
    do {
        const auto end = text.find('.', start);
        auto part = text.substr(start, end == std::string::npos ? end : end - start);
        if (part.empty() || part.find_first_not_of("0123456789") != std::string::npos) return {};
        const auto nonzero = part.find_first_not_of('0');
        parts.push_back(nonzero == std::string::npos ? "0" : part.substr(nonzero));
        if (end == std::string::npos) break;
        start = end + 1;
    } while (true);
    while (parts.size() > 1 && parts.back() == "0") parts.pop_back();
    return parts;
}

int compareVersions(const std::vector<std::string> &left,
                    const std::vector<std::string> &right) {
    for (size_t index = 0; index < std::max(left.size(), right.size()); ++index) {
        const auto a = index < left.size() ? left[index] : "0";
        const auto b = index < right.size() ? right[index] : "0";
        if (a.size() != b.size()) return a.size() < b.size() ? -1 : 1;
        if (a != b) return a < b ? -1 : 1;
    }
    return 0;
}

struct Lease {
    HANDLE handle = INVALID_HANDLE_VALUE;
    ~Lease() { if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle); }
    bool acquire(const fs::path &path, bool optional = false) {
        handle = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_DELETE,
            nullptr, optional ? OPEN_EXISTING : OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        return handle != INVALID_HANDLE_VALUE || (optional && GetLastError() == ERROR_FILE_NOT_FOUND);
    }
};

void requirePlain(const fs::path &path) {
    const auto attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT))
        throw std::runtime_error("Cannot copy a linked or unreadable save path");
}

void flushFile(const fs::path &path) {
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) throw std::runtime_error("Cannot flush copied save");
    const bool ok = FlushFileBuffers(file) != 0;
    CloseHandle(file);
    if (!ok) throw std::runtime_error("Cannot flush copied save");
}

void publishDirectory(const fs::path &from, const fs::path &to) {
    if (!MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_WRITE_THROUGH))
        throw std::runtime_error("Cannot publish save directory; recovery copy retained: " + utf8(windowsError(GetLastError())));
}

bool hostOnly(const fs::path &relative) {
    const auto name = relative.filename().wstring();
    return name == L".kiki-state-v1" || name == L".kiki-save-upgrade-v1" || name == L".kiki-save-choice-v1" ||
        name == L".kiki-save-lineage-v1" || name == L".kiki-save-lineage-v1.pending" ||
        name == L".kiki-runtime.lock" ||
        relative == fs::path(L"local_ic")/L"scan_request.conf" ||
        relative == fs::path(L"local_ic")/L"scan_request.claimed" ||
        (relative.begin()->native().size() >= 7 &&
         relative.begin()->native().compare(relative.begin()->native().size() - 7, 7, L"_recomp") == 0);
}


std::vector<fs::path> children(const fs::path &root) {
    requirePlain(root);
    std::vector<fs::path> result;
    WIN32_FIND_DATAW data{};
    HANDLE search = FindFirstFileW((root / L"*").c_str(), &data);
    if (search == INVALID_HANDLE_VALUE) {
        if (GetLastError() == ERROR_FILE_NOT_FOUND) return result;
        throw std::runtime_error("Cannot enumerate saved progress");
    }
    do {
        if (wcscmp(data.cFileName, L".") && wcscmp(data.cFileName, L".."))
            result.push_back(root / data.cFileName);
    } while (FindNextFileW(search, &data));
    const auto code = GetLastError(); FindClose(search);
    if (code != ERROR_NO_MORE_FILES) throw std::runtime_error("Save enumeration failed");
    std::sort(result.begin(), result.end());
    return result;
}

void walk(const fs::path &root, const fs::path &relative,
          const std::function<void(const fs::path &, const fs::path &, bool)> &visit,
          unsigned depth = 0) {
    if (depth >= 128) throw std::runtime_error("Save directory nesting is too deep");
    for (const auto &path : children(root / relative)) {
        requirePlain(path);
        const auto next = relative / path.filename();
        if (hostOnly(next)) continue;
        const auto attributes = GetFileAttributesW(path.c_str());
        const bool directory = (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        visit(path, next, directory);
        if (directory) walk(root, next, visit, depth + 1);
    }
}

std::vector<fs::path> olderSaves(const fs::path &destination, const std::wstring &profile) {
    std::string installation;
    if (!installationIdFromProfileId(profile, &installation, nullptr)) return {};
    const auto dash = installation.find('-');
    const auto prefix = installation.substr(0, dash + 1);
    const auto target = versionParts(installation.substr(dash + 1));
    if (destination.filename() != fs::path(wide(installation)) || target.empty()) return {};
    requirePlain(destination.parent_path());
    std::vector<std::pair<std::vector<std::string>, fs::path>> found;
    for (const auto &path : children(destination.parent_path())) {
        const auto name = path.filename().string();
        if (name.compare(0, prefix.size(), prefix) != 0) continue;
        const auto version = versionParts(name.substr(prefix.size()));
        if (version.empty() || compareVersions(version, target) >= 0) continue;
        requirePlain(path);
        if (fs::is_directory(path)) found.push_back({version, path});
    }
    std::sort(found.begin(), found.end(), [](const auto &a, const auto &b) {
        return compareVersions(a.first, b.first) > 0;
    });
    std::vector<fs::path> result;
    for (const auto &entry : found) result.push_back(entry.second);
    return result;
}

std::string saveFingerprint(const fs::path &state) {
    requirePlain(state);
    std::vector<std::string> entries;
    walk(state, {}, [&](const fs::path &path, const fs::path &relative, bool directory) {
        std::string digest;
        if (!directory && !hashFileSha256(path.wstring(), &digest, nullptr))
            throw std::runtime_error("Cannot read save for comparison");
        entries.push_back(relative.generic_string() + "=" + digest);
    });
    std::sort(entries.begin(), entries.end());
    std::string result;
    for (const auto &entry : entries) result += entry + "\n";
    return result;
}

using Records = std::map<std::string, std::string>;

std::string recordDigest(const std::string &bytes) {
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0)
        throw std::runtime_error("Cannot initialize player record comparison");
    unsigned char digest[32]{};
    const auto status = BCryptHash(algorithm, nullptr, 0,
        reinterpret_cast<PUCHAR>(const_cast<char *>(bytes.data())),
        static_cast<ULONG>(bytes.size()), digest, sizeof(digest));
    BCryptCloseAlgorithmProvider(algorithm, 0);
    if (status < 0) throw std::runtime_error("Cannot compare player record");
    constexpr char hex[] = "0123456789abcdef";
    std::string result;
    for (const auto byte : digest) { result += hex[byte >> 4]; result += hex[byte & 15]; }
    return result;
}

bool readRecordJson(const fs::path &path, json::Value *document) {
    requirePlain(path);
    if (path.extension() != L".json" || fs::file_size(path) > 262144) return false;
    std::ifstream input(path, std::ios::binary);
    const std::string bytes(std::istreambuf_iterator<char>(input), {});
    return !input.bad() && json::parse(bytes, document, nullptr, 262144);
}

// A legacy data-store record remains authoritative for its key until that
// exact key has a schema-2 replacement. Merely having a .d directory does
// not mean that every legacy slot has migrated. This is an IC storage rule,
// independent of the game that owns the opaque payload.
bool supersededLegacyRecord(const fs::path &path, const json::Value &document) {
    const auto name = path.filename().wstring();
    if (!name.ends_with(L".data_store.json")) return false;
    const auto schema = document.find("schema"), request = document.find("request");
    const auto owner = document.find("user_uuid");
    std::int64_t version = 0;
    if (!schema || !schema->integer(&version) || version != 1 ||
        !request || !request->isObject() || !owner || !owner->isString()) return false;
    const auto key = request->find("key");
    if (key && (!key->isString() || key->string().empty())) return false;
    const auto leaf = key ? recordDigest(key->string()) : "default";
    const auto replacement = path.parent_path() / (name.substr(0, name.size()-5)+L".d") /
        wide(leaf+".json");
    if (!fs::exists(replacement)) return false;
    json::Value current;
    if (!readRecordJson(replacement, &current)) return false;
    const auto currentSchema = current.find("schema"), currentOwner = current.find("user_uuid");
    const auto currentKey = current.find("key"), currentRequest = current.find("request");
    const auto requestKey = currentRequest ? currentRequest->find("key") : nullptr;
    if (!currentSchema || !currentSchema->integer(&version) || version != 2 ||
        !currentOwner || !currentOwner->isString() || currentOwner->string() != owner->string() ||
        !currentRequest || !currentRequest->isObject() || !currentKey) return false;
    return key ? currentKey->isString() && currentKey->string() == key->string() &&
        requestKey && requestKey->isString() && requestKey->string() == key->string()
        : currentKey->isNull() && !requestKey;
}

Records playerRecords(const fs::path &state) {
    Records records;
    const auto players = state/L"local_ic"/L"player_data";
    if (!fs::exists(players)) return records;
    walk(players, {}, [&](const fs::path &path, const fs::path &relative, bool directory) {
        if (directory) return;
        std::string digest;
        if (!hashFileSha256(path.wstring(), &digest, nullptr))
            throw std::runtime_error("Cannot read saved player record");
        json::Value document;
        if (readRecordJson(path, &document)) {
            if (supersededLegacyRecord(path, document)) return;
            const auto request = document.find("request");
            const auto payload = request ? request->find("payload") : nullptr;
            // Compare game payloads, not request timestamps or JSON spacing.
            // This describes equality; it never validates or converts saves.
            if (payload) digest = recordDigest(json::encode(*payload));
            else {
                // IC owns this envelope timestamp, not the game's record.
                // Keep unknown members, checksums and all progress intact.
                const auto schema = document.find("schema"), owner = document.find("user_uuid");
                std::int64_t version = 0;
                if (schema && schema->integer(&version) && version == 1 &&
                    owner && owner->isString() && document.find("properties") &&
                    document.find("persistent_player_data") && document.find("achievements")) {
                    auto envelope = document.object();
                    envelope.erase("updated_unix");
                    document = json::Value(std::move(envelope));
                }
                digest = recordDigest(json::encode(document));
            }
        }
        records[(fs::path(L"local_ic")/L"player_data"/relative).generic_string()] = digest;
    });
    return records;
}

json::Value readLineage(const fs::path &state) {
    const auto path = state/L".kiki-save-lineage-v1";
    if (!fs::exists(path)) return {};
    requirePlain(path);
    if (fs::file_size(path) > 4*1024*1024) throw std::runtime_error("Save version history is too large");
    std::ifstream input(path, std::ios::binary);
    const std::string bytes(std::istreambuf_iterator<char>(input), {});
    json::Value value;
    if (!json::parse(bytes, &value, nullptr, 4*1024*1024))
        throw std::runtime_error("Cannot read save version history");
    return value;
}

void requireForwardVersion(const fs::path &state, const std::wstring &profile) {
    const auto lineage = readLineage(state);
    const auto minimum = lineage.find("minimum_version");
    if (!minimum) return;
    const auto slash = profile.find(L'/');
    const auto target = versionParts(utf8(profile.substr(slash+1)));
    const auto floor = versionParts(minimum->string());
    if (!minimum->isString() || floor.empty() || target.empty())
        throw std::runtime_error("Invalid save minimum version");
    if (compareVersions(target, floor) < 0)
        throw std::runtime_error("This progress requires game version " + minimum->string() +
            " or later. Use the retained older-version backup to play an older version.");
}

bool unchangedAncestor(const SaveUpgradeOption &older, const SaveUpgradeOption &newer) {
    const auto lineage = readLineage(fs::path(newer.path));
    const auto ancestors = lineage.find("ancestors");
    if (!ancestors || !ancestors->isObject()) return false;
    const auto saved = ancestors->find(fs::path(older.path).filename().string());
    if (!saved || !saved->isObject() || saved->object().size() != older.records.size()) return false;
    for (const auto &[key, hash] : older.records) {
        const auto value = saved->find(key);
        if (!value) return false;
        if (value->string() != hash) {
            // Lineage written before canonical IC comparison used file hashes.
            // Accept that exact retained byte snapshot, never a changed record.
            const auto file = fs::path(older.path)/wide(key);
            requirePlain(file);
            std::string original;
            if (!hashFileSha256(file.wstring(), &original, nullptr) || original != value->string()) return false;
        }
    }
    return true;
}

std::wstring saveSummary(const fs::path &state, const std::wstring &profile) {
    std::wstring result;
    size_t records = 0;
    fs::file_time_type newest = fs::file_time_type::min();
    const auto players = state / L"local_ic" / L"player_data";
    if (fs::is_directory(players)) walk(players, {}, [&](const fs::path &path, const fs::path &, bool directory) {
        requirePlain(path);
        if (directory || path.extension() != L".json") return;
        ++records;
        if (result.size() > 3000) return;
        newest = std::max(newest, fs::last_write_time(path));
        // Presentation only: never accept, reject or transform a save using
        // these fields. Unknown game formats still copy byte-for-byte.
        if (profile.find(L"DUNGEONS_AND_DRAGONS_") != 0 || fs::file_size(path) > 262144 ||
            !path.parent_path().filename().wstring().ends_with(L".data_store.d")) return;
        std::ifstream stream(path, std::ios::binary);
        const std::string bytes(std::istreambuf_iterator<char>(stream), {});
        json::Value document;
        if (!json::parse(bytes, &document, nullptr, 262144)) return;
        const auto request = document.find("request");
        const auto payload = request ? request->find("payload") : nullptr;
        const auto party = payload ? payload->find("party") : nullptr;
        const auto characters = party ? party->find("characters") : nullptr;
        if (!characters || !characters->isArray() || characters->array().empty()) return;
        const auto &character = characters->array().front();
        const auto name = character.find("NAME"), kind = character.find("CLASS");
        const auto xp = character.find("XP"), gold = character.find("GOLD"), slot = payload->find("slot");
        if (!name || !name->isString()) return;
        if (!result.empty()) result += L"; ";
        std::int64_t slotNumber = -1;
        const auto slotLabel = slot && slot->integer(&slotNumber) && slotNumber >= 0 && slotNumber < 100
            ? std::to_wstring(slotNumber + 1) : L"?";
        result += L"Slot " + slotLabel + L": " + wide(name->string());
        if (kind && kind->isString()) result += L" — " + wide(kind->string());
        if (xp && xp->isNumber()) result += L", " + wide(xp->numberToken()) + L" XP";
        if (gold && gold->isNumber()) result += L", " + wide(gold->numberToken()) + L" gold";

    });
    if (result.empty()) result = std::to_wstring(records) + L" saved player records; table settings included";
    if (newest != fs::file_time_type::min()) {
        const auto system = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
            newest - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
        const auto stamp = std::chrono::system_clock::to_time_t(system);
        std::tm time{}; localtime_s(&time, &stamp);
        wchar_t label[64]{}; std::wcsftime(label, 64, L"%Y-%m-%d %H:%M", &time);
        result += L"; Last player save: " + std::wstring(label);
    }
    return result;
}

fs::path pendingPath(const fs::path &state) { return fs::path(state.wstring() + L".kiki-upgrade-pending"); }
}  // namespace

static bool recoverSaveUpgradeLocked(const std::wstring &state, std::wstring *error);

static void writeLineage(const fs::path &stage, const std::wstring &profile,
                         const std::vector<SaveUpgradeOption> &sources) {
    json::Value::Object ancestors;
    // Oldest first so a more recent branch's history wins duplicate entries.
    for (auto source = sources.rbegin(); source != sources.rend(); ++source) {
        const auto prior = readLineage(fs::path(source->path));
        const auto inherited = prior.find("ancestors");
        if (inherited && inherited->isObject())
            for (const auto &[name, records] : inherited->object()) ancestors[name] = records;
    }
    // Today's compared records supersede inherited snapshots of those branches.
    for (const auto &source : sources) {
        json::Value::Object records;
        for (const auto &[key, hash] : source.records) records.emplace(key, json::Value(hash));
        ancestors[fs::path(source.path).filename().string()] = json::Value(std::move(records));
    }
    const auto path = stage/L".kiki-save-lineage-v1", temporary = stage/L".kiki-save-lineage-v1.pending";
    if (fs::exists(path)) requirePlain(path);
    if (fs::exists(temporary)) requirePlain(temporary);
    std::ofstream output(temporary, std::ios::binary);
    output << json::encode(json::Value(json::Value::Object{
        {"minimum_version", json::Value(utf8(profile.substr(profile.find(L'/')+1)))},
        {"ancestors", json::Value(std::move(ancestors))}}));
    output.close();
    if (!output) throw std::runtime_error("Cannot record the save version history");
    flushFile(temporary);
    if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        throw std::runtime_error("Cannot publish the save version history");
}

// The caller owns both destination host leases. A fresh version receives a
// verified independent copy. Only nonconflicting player records may be combined;
// the guest's opaque settings and campaign payloads are never rewritten.
static bool copyGameSave(const std::wstring &state, const std::wstring &profile,
                         const fs::path &source, const SaveUpgradeReview *review,
                         const SaveUpgradeOption *choice, std::wstring *error,
                         bool sourceAlreadyLocked = false) {
    fs::path stage;
    bool ownsStage = false;
    try {
        const fs::path destination(extendedLengthPath(state));
        if (!review && fs::exists(destination)) return true;
        std::string installation;
        if (!installationIdFromProfileId(profile, &installation, error)) return false;
        Lease gadget, plugin, runtime;
        auto sourceLease = [](Lease &lease, const fs::path &path) {
            if (!lease.acquire(path)) throw std::runtime_error(
                "Close the previous version before carrying its saves forward (" +
                path.filename().string() + "): " + utf8(windowsError(GetLastError())));
        };
        if (source != destination && !sourceAlreadyLocked) {
            sourceLease(gadget, source.parent_path() / (L"." + source.filename().wstring() + L".kiki-session.lock"));
            sourceLease(plugin, fs::path(source.wstring() + L".kiki.lock"));
            sourceLease(runtime, source / L".kiki-runtime.lock");
        }
        std::vector<std::unique_ptr<Lease>> comparisonLeases;
        if (review && review->combineRecords) for (const auto &compared : review->comparedSaves) {
            const fs::path path(compared.path);
            if (path != source && path != destination) for (const auto &lock : {
                path.parent_path()/(L"."+path.filename().wstring()+L".kiki-session.lock"),
                fs::path(path.wstring()+L".kiki.lock"), path/L".kiki-runtime.lock"}) {
                auto lease = std::make_unique<Lease>();
                sourceLease(*lease, lock);
                comparisonLeases.push_back(std::move(lease));
            }
            if (saveFingerprint(path) != compared.fingerprint)
                throw std::runtime_error("Saved progress changed during automatic migration; compare again");
        }
        requireForwardVersion(source, profile);
        if (review && (saveFingerprint(source) != choice->fingerprint ||
            saveFingerprint(destination) != review->destinationFingerprint))
            throw std::runtime_error("Saved progress changed while the choice was open; compare it again");
        const auto marker = source / L".kiki-state-v1";
        requirePlain(marker);
        std::ifstream input(marker, std::ios::binary);
        const std::string contents(std::istreambuf_iterator<char>(input), {});
        if (input.bad() || contents != "format=1\ninstallation_id=" + source.filename().string() + "\n")
            throw std::runtime_error("The previous save has an invalid installation identity");
        input.close(); // The base can be the destination during a record union.
        for (const auto &name : {L"data", L"connectivity", L"tmp", L"var/tmp"}) {
            bool exists = false;
            if (!inspectStateDirectory(source.wstring(), name, &exists, error)) return false;
            if (!exists) throw std::runtime_error("The previous save is incomplete; it was not replaced with defaults");
        }
        stage = destination.parent_path() / (L"." + destination.filename().wstring() +
            L".kiki-upgrade-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
        if (!fs::create_directory(stage)) throw std::runtime_error("Cannot create save upgrade staging");
        ownsStage = true;
        std::string hashes;
        walk(source, {}, [&](const fs::path &path, const fs::path &relative, bool directory) {
            const auto next = stage / relative;
            if (directory) { fs::create_directory(next); return; }
            fs::copy_file(path, next);
            flushFile(next);
            std::string before, after;
            if (!hashFileSha256(path.wstring(), &before, error) ||
                !hashFileSha256(next.wstring(), &after, error) || before != after)
                throw std::runtime_error("Save copy verification failed");
            hashes += before + "  " + relative.generic_string() + "\n";
        });
        std::vector<SaveUpgradeOption> lineageSources;
        if (review && review->combineRecords) {
            lineageSources = review->options;
            auto combined = choice->records;
            for (const auto &option : review->options) {
                const fs::path other(option.path);
                if (other == source) continue;
                requireForwardVersion(other, profile);
                const auto otherMarker = other/L".kiki-state-v1";
                requirePlain(otherMarker);
                std::ifstream markerInput(otherMarker, std::ios::binary);
                const std::string markerBytes(std::istreambuf_iterator<char>(markerInput), {});
                if (markerBytes != "format=1\ninstallation_id=" + other.filename().string() + "\n")
                    throw std::runtime_error("An earlier save has an invalid installation identity");
                if (saveFingerprint(other) != option.fingerprint)
                    throw std::runtime_error("Saved progress changed during automatic migration; retry");
                for (const auto &[key, digest] : option.records) {
                    const auto found = combined.find(key);
                    if (found != combined.end()) {
                        if (found->second != digest) throw std::runtime_error("Player records conflict; compare again");
                        continue;
                    }
                    fs::path relative(wide(key));
                    relative.make_preferred();
                    const auto next = stage/relative;
                    requirePlain(other/relative);
                    fs::create_directories(next.parent_path());
                    fs::copy_file(other/relative, next);
                    flushFile(next);
                    std::string before, after;
                    if (!hashFileSha256((other/relative).wstring(), &before, error) ||
                        !hashFileSha256(next.wstring(), &after, error) || before != after)
                        throw std::runtime_error("Player record copy verification failed");
                    hashes += before + "  " + key + "\n";
                    combined.emplace(key, digest);
                }
            }
        } else if (review) lineageSources = review->options;
        else if (choice) lineageSources.push_back(*choice);
        else lineageSources.push_back({source.wstring(), {}, {}, {}, playerRecords(source)});
        writeLineage(stage, profile, lineageSources);
        if (!ensureStateIdentityMarker(stage.wstring(), profile, error))
            throw std::runtime_error("Cannot identify the new save copy");
        flushFile(stage/L".kiki-state-v1");
        std::ofstream record(stage / L".kiki-save-upgrade-v1", std::ios::binary);
        record << "format=1\nsource=" << source.filename().string() << "\ndestination=" << installation
               << "\ncompatibility=guest-owned\n";
        if (review) record << "backup=save-upgrade-backups/" << installation << '/' << stage.filename().string() << '\n';
        record << '\n' << hashes;
        record.close();
        if (!record) throw std::runtime_error("Cannot record the save copy provenance");
        flushFile(stage/L".kiki-save-upgrade-v1");
        fs::path backup;
        if (review) {
            const auto folder = destination.parent_path().parent_path() / L"save-upgrade-backups" / destination.filename();
            fs::create_directories(folder);
            requirePlain(folder);
            backup = folder / stage.filename();
            // Keep the runtime lock at its original path. Windows cannot rename
            // a directory containing an open file even with delete sharing.
            fs::create_directory(backup);
            json::Value::Array originals, incoming;
            for (const auto &path : children(destination))
                if (path.filename() != L".kiki-runtime.lock") {
                    requirePlain(path);
                    originals.emplace_back(utf8(path.filename().wstring()));
                }
            for (const auto &path : children(stage))
                incoming.emplace_back(utf8(path.filename().wstring()));
            std::ofstream transaction(stage/L".kiki-save-transaction.json", std::ios::binary);
            transaction << json::encode(json::Value(json::Value::Object{
                {"originals", json::Value(originals)}, {"incoming", json::Value(incoming)}}));
            transaction.close();
            if (!transaction) throw std::runtime_error("Cannot record save recovery entries");
            flushFile(stage/L".kiki-save-transaction.json");
            std::ofstream pending(pendingPath(destination), std::ios::binary);
            pending << stage.filename().string() << '\n';
            pending.close();
            if (!pending) throw std::runtime_error("Cannot record save recovery transaction");
            flushFile(pendingPath(destination));
            for (const auto &entry : originals) {
                const auto leaf = fs::path(wide(entry.string()));
                publishDirectory(destination/leaf, backup/leaf);
            }
            for (const auto &entry : incoming) {
                const auto leaf = fs::path(wide(entry.string()));
                publishDirectory(stage/leaf, destination/leaf);
            }
            // Removing the pending record commits the replacement. Until then,
            // recovery returns installed entries to staging and restores originals.
            fs::remove(pendingPath(destination));
            std::error_code cleanup;
            fs::remove(stage/L".kiki-save-transaction.json", cleanup);
            if (!cleanup) fs::remove(stage, cleanup); // Committed; cleanup cannot undo success.
        } else {
            publishDirectory(stage, destination);
        }
        ownsStage = false;
        stage.clear();
        return true;
    } catch (const std::exception &failure) {
        if (review) recoverSaveUpgradeLocked(state, nullptr);
        if (error) *error = L"Saved progress could not be carried forward: " + wide(failure.what());
        if (error && ownsStage) *error += L"\nStaged copy retained: " + displayPath(stage.wstring());
        return false;
    }
}

static bool recoverSaveUpgradeLocked(const std::wstring &state, std::wstring *error) {
    try {
        const fs::path destination(extendedLengthPath(state)), pending = pendingPath(destination);
        if (!fs::exists(pending)) return true;
        requirePlain(pending);
        std::ifstream input(pending, std::ios::binary);
        std::string leaf; std::getline(input, leaf);
        if (!input) throw std::runtime_error("Cannot read pending save recovery record");
        input.close();
        const auto expected = "." + destination.filename().string() + ".kiki-upgrade-";
        if (leaf.compare(0, expected.size(), expected) != 0 || fs::path(leaf).filename() != fs::path(leaf))
            throw std::runtime_error("Invalid pending save recovery record");
        const auto backup = destination.parent_path().parent_path() / L"save-upgrade-backups" / destination.filename() / fs::path(wide(leaf));
        const auto stage = destination.parent_path()/fs::path(wide(leaf));
        const auto transactionPath = stage/L".kiki-save-transaction.json";
        if (fs::exists(transactionPath)) {
            requirePlain(transactionPath);
            std::ifstream transaction(transactionPath, std::ios::binary);
            const std::string bytes(std::istreambuf_iterator<char>(transaction), {});
            json::Value record;
            if (!json::parse(bytes, &record)) throw std::runtime_error("Invalid save recovery entries");
            auto entries = [&](const char *key) {
                const auto value = record.find(key);
                if (!value || !value->isArray()) throw std::runtime_error("Missing save recovery entries");
                std::vector<fs::path> paths;
                for (const auto &item : value->array()) {
                    const auto path = fs::path(wide(item.string()));
                    if (!item.isString() || path.empty() || path.filename() != path ||
                        path == L"." || path == L".." || path == L".kiki-runtime.lock")
                        throw std::runtime_error("Invalid save recovery entry");
                    paths.push_back(path);
                }
                return paths;
            };
            const auto incoming = entries("incoming"), originals = entries("originals");
            requirePlain(destination); requirePlain(stage); requirePlain(backup);
            for (const auto &name : incoming) {
                if (!fs::exists(stage/name) && fs::exists(destination/name))
                    publishDirectory(destination/name, stage/name);
            }
            for (const auto &name : originals) {
                if (fs::exists(backup/name)) publishDirectory(backup/name, destination/name);
            }
        } else if (!fs::exists(destination)) {
            requirePlain(backup); publishDirectory(backup, destination);
        }
        fs::remove(pending);
        return true;
    } catch (const std::exception &failure) {
        if (error) *error = L"Save recovery needs attention: " + wide(failure.what());
        return false;
    }
}

// Host leases are owned by prepareGameState. Recovery must also exclude a
// runtime started directly against an existing destination.
bool recoverSaveUpgrade(const std::wstring &state, std::wstring *error) {
    try {
        const fs::path destination(extendedLengthPath(state));
        if (!fs::exists(pendingPath(destination))) return true;
        Lease runtime;
        if (fs::exists(destination) && !runtime.acquire(destination/L".kiki-runtime.lock"))
            throw std::runtime_error("Close this game before recovering saved progress");
        return recoverSaveUpgradeLocked(state, error);
    } catch (const std::exception &failure) {
        if (error) *error = L"Save recovery needs attention: " + wide(failure.what());
        return false;
    }
}

bool carryForwardGameSave(const std::wstring &state, const std::wstring &profile, std::wstring *error) {
    try {
        if (!recoverSaveUpgrade(state, error)) return false;
        if (fs::exists(extendedLengthPath(state))) {
            requireForwardVersion(fs::path(extendedLengthPath(state)), profile);
            return true;
        }
        const auto candidates = olderSaves(fs::path(extendedLengthPath(state)), profile);
        if (candidates.empty()) return true;
        if (candidates.size() > 1) {
            // With no IC player records, opaque NVRAM/settings still belong to
            // the game. Carry the newest earlier complete state into a fresh
            // version. Hold every candidate's leases through inspection/copy so
            // a player record cannot appear between these decisions.
            std::vector<std::unique_ptr<Lease>> leases;
            for (const auto &candidate : candidates) {
                for (const auto &lock : {
                    candidate.parent_path()/(L"."+candidate.filename().wstring()+L".kiki-session.lock"),
                    fs::path(candidate.wstring()+L".kiki.lock"), candidate/L".kiki-runtime.lock"}) {
                    auto lease = std::make_unique<Lease>();
                    if (!lease->acquire(lock))
                        throw std::runtime_error("Close previous game versions before carrying saved progress forward");
                    leases.push_back(std::move(lease));
                }
                // Nonempty versions use the record-conflict review after the
                // destination is seeded for recoverable replacement.
                if (!playerRecords(candidate).empty()) return true;
            }
            return copyGameSave(state, profile, candidates.front(), nullptr, nullptr, error, true);
        }
        return copyGameSave(state, profile, candidates.front(), nullptr, nullptr, error);
    } catch (const std::exception &failure) {
        if (error) *error = wide(failure.what());
        return false;
    }
}

bool requiresProgressReview(const std::wstring &profile) {
    auto game = profile.substr(0, profile.find(L'/'));
    std::transform(game.begin(), game.end(), game.begin(),
        [](wchar_t c) { return static_cast<wchar_t>(std::towupper(c)); });
    return game == L"DUNGEONS_AND_DRAGONS_LE" || game == L"DUNGEONS_AND_DRAGONS_PRO";
}

bool inspectLaunchSaveUpgrade(const std::wstring &state, const std::wstring &profile,
                              SaveUpgradeReview *review, std::wstring *error) {
    if (requiresProgressReview(profile))
        return inspectSaveUpgrade(state, profile, review, error);
    *review = {};
    if (error) error->clear();
    return true;
}

bool inspectSaveUpgrade(const std::wstring &state, const std::wstring &profile,
                        SaveUpgradeReview *review, std::wstring *error) {
    *review = {};
    review->state = state;
    review->profile = profile;
    try {
        const fs::path destination(extendedLengthPath(state));
        if (!fs::exists(destination)) return true;
        requireForwardVersion(destination, profile);
        if (fs::exists(destination/L".kiki-save-upgrade-v1") ||
            fs::exists(destination/L".kiki-save-choice-v1")) return true;
        auto candidates = olderSaves(destination, profile);
        if (candidates.empty()) return true;
        candidates.insert(candidates.begin(), destination);
        for (const auto &path : candidates) {
            Lease gadget, plugin, runtime;
            if (!gadget.acquire(path.parent_path()/(L"." + path.filename().wstring()+L".kiki-session.lock")) ||
                !plugin.acquire(fs::path(path.wstring()+L".kiki.lock")) ||
                !runtime.acquire(path/L".kiki-runtime.lock"))
                throw std::runtime_error("Close this game before comparing saved progress");
            const auto name = path.filename().wstring();
            const auto fingerprint = saveFingerprint(path);
            if (path == destination) review->destinationFingerprint = fingerprint;
            auto records = playerRecords(path);
            SaveUpgradeOption option{path.wstring(), name.substr(name.find(L'-')+1),
                records.empty() ? std::wstring() : saveSummary(path, profile), fingerprint, std::move(records)};
            review->comparedSaves.push_back(option);
            if (!option.records.empty()) review->options.push_back(std::move(option));
        }
        // Unchanged ancestors are recovery copies, not competing progress.
        // If someone plays an older copy again, its record hashes change and
        // it becomes a separate branch that must be compared normally.
        std::vector<SaveUpgradeOption> leaves;
        for (const auto &option : review->options) {
            bool ancestor = false;
            for (const auto &newer : review->options)
                if (compareVersions(versionParts(utf8(option.version)), versionParts(utf8(newer.version))) < 0 &&
                    unchangedAncestor(option, newer)) { ancestor = true; break; }
            if (!ancestor) leaves.push_back(option);
        }
        review->options = std::move(leaves);
        Records combined;
        bool conflict = false;
        for (const auto &option : review->options)
            for (const auto &[key, digest] : option.records) {
                const auto [found, inserted] = combined.emplace(key, digest);
                if (!inserted && found->second != digest) conflict = true;
            }
        if (!conflict && !review->options.empty()) {
            // Current state wins for settings if it has progress. Otherwise
            // take the newest nonempty version and add distinct opaque records.
            review->combineRecords = review->options.front().path != destination.wstring() ||
                combined != review->options.front().records;
            if (!applySaveUpgradeChoice(*review, 0, error)) { review->options.clear(); return false; }
            if (review->combineRecords)
                review->notice = L"Found earlier saved progress and carried it forward. This copy is for " +
                    profile.substr(profile.find(L'/')+1) + L" or later; earlier copies are retained for recovery.";
            review->options.clear();
        } else if (conflict) {
            // Identical copies do not need duplicate buttons.
            std::vector<SaveUpgradeOption> distinct;
            for (const auto &option : review->options)
                if (std::none_of(distinct.begin(), distinct.end(), [&](const auto &item) { return item.records == option.records; }))
                    distinct.push_back(option);
            review->options = std::move(distinct);
        }
        return true;
    } catch (const std::exception &failure) {
        if (error) *error = L"Cannot compare saved progress: " + wide(failure.what());
        review->options.clear(); return false;
    }
}

bool applySaveUpgradeChoice(const SaveUpgradeReview &review, size_t selected, std::wstring *error) {
    try {
        if (review.options.empty() || selected >= review.options.size()) throw std::runtime_error("Invalid save choice");
        const fs::path destination(extendedLengthPath(review.state));
        Lease gadget, plugin, runtime;
        if (!gadget.acquire(destination.parent_path()/(L"."+destination.filename().wstring()+L".kiki-session.lock")) ||
            !plugin.acquire(fs::path(extendedLengthPath(review.state+L".kiki.lock"))) || !runtime.acquire(destination/L".kiki-runtime.lock"))
            throw std::runtime_error("Close this game before choosing saved progress");
        if (!recoverSaveUpgradeLocked(review.state, error)) return false;
        requireForwardVersion(destination, review.profile);
        if (saveFingerprint(destination) != review.destinationFingerprint)
            throw std::runtime_error("Saved progress changed; compare it again");
        const fs::path source(review.options[selected].path);
        if (source != destination || review.combineRecords) {
            const auto candidates = olderSaves(destination, review.profile);
            if (source != destination && std::find(candidates.begin(), candidates.end(), source) == candidates.end())
                throw std::runtime_error("Selected save is no longer an earlier version of this game");
            return copyGameSave(review.state, review.profile, source, &review, &review.options[selected], error);
        }
        std::vector<std::unique_ptr<Lease>> comparedLeases;
        for (const auto &compared : review.comparedSaves) {
            const fs::path path(compared.path);
            if (path == destination) continue;
            for (const auto &lock : {path.parent_path()/(L"."+path.filename().wstring()+L".kiki-session.lock"),
                fs::path(path.wstring()+L".kiki.lock"), path/L".kiki-runtime.lock"}) {
                auto lease = std::make_unique<Lease>();
                if (!lease->acquire(lock)) throw std::runtime_error("Close other versions before choosing progress");
                comparedLeases.push_back(std::move(lease));
            }
            if (saveFingerprint(path) != compared.fingerprint)
                throw std::runtime_error("Saved progress changed; compare it again");
        }
        writeLineage(destination, review.profile, review.options);
        std::ofstream decision(destination/L".kiki-save-choice-v1", std::ios::binary);
        decision << "format=1\nchoice=keep-current\n"; decision.close();
        if (!decision) throw std::runtime_error("Cannot remember the save choice");
        flushFile(destination/L".kiki-save-choice-v1");
        return true;
    } catch (const std::exception &failure) {
        if (error) *error = L"Saved progress was not changed: " + wide(failure.what());
        return false;
    }
}
}  // namespace kiki::native::detail
