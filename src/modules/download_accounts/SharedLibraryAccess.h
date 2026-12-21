#pragma once
#include "GoogleDriveAccount.h"
#include <charconv>
#include <map>
#include <set>

namespace kiki::native::google_drive {
// These responses are scoped to one lookup. Never persist them as credentials.
struct Grants {
    bool verified = false;
    bool full = false;
    std::set<std::string> ids;

    bool allows(const std::string &id) const {
        return !id.empty() && (full || ids.count(id) != 0);
    }
};

struct GameFiles {
    struct Pin { std::string size, checksum; };
    struct RomSet {
        std::wstring id;
        std::uint64_t bytes;
        std::string checksum;
        bool legacy;
    };
    bool verified = false, full = false;
    std::map<std::string, Pin> pins;
    std::map<std::pair<std::wstring, std::wstring>, RomSet> romsets;

    bool hasDownloads() const {
        return verified && (full || !pins.empty() || !romsets.empty());
    }

    // Even a full member needs an explicit, currently issued version pin.
    const RomSet *romSet(const std::wstring &game, const std::wstring &version) const {
        const auto it = romsets.find({game, version});
        return verified && it != romsets.end() ? &it->second : nullptr;
    }

    bool allowsRomSet(const std::wstring &game, const std::wstring &version, const std::wstring &id,
                      std::uint64_t bytes, const std::string &checksum) const {
        const auto *offer = romSet(game, version);
        return offer && offer->id == id && offer->bytes == bytes && offer->checksum == checksum;
    }

    bool allowsFile(const std::wstring &id, std::uint64_t bytes, const std::string &checksum) const {
        if (id.empty()) return false;
        if (full) return true;
        auto it = pins.find(std::string(id.begin(), id.end()));
        return it != pins.end() && it->second.size == std::to_string(bytes) && it->second.checksum == checksum;
    }
};

inline Grants parseGrants(const json::Value &document, const char *key) {
    const auto full = document.find("full");
    const auto ids = document.find(key);
    if (!full || !full->isBoolean() || !ids || !ids->isArray()) return {};
    if (full->boolean() && !ids->array().empty()) return {};
    Grants grants;
    grants.full = full->boolean();
    for (const auto &id : ids->array()) {
        if (!id.isString() || id.string().empty()) return {};
        grants.ids.insert(id.string());
    }
    grants.verified = true;
    return grants;
}

inline GameFiles parseGameFiles(const json::Value &document) {
    const auto full = document.find("full");
    const auto files = document.find("files");
    if (!full || !full->isBoolean() || !files || !files->isArray()) return {};
    if (full->boolean() && !files->array().empty()) return {};
    GameFiles grants;
    grants.full = full->boolean();
    for (const auto &entry : files->array()) {
        const auto id = entry.find("id"), size = entry.find("size"), checksum = entry.find("checksum");
        if (!id || !id->isString() || id->string().empty() || !size || !size->isString() ||
            !checksum || !checksum->isString() || checksum->string().empty()) return {};
        if (!grants.pins.emplace(id->string(), GameFiles::Pin{size->string(),checksum->string()}).second) return {};
    }
    if (const auto sets = document.find("romsets")) {
        if (!sets->isArray()) return {};
        std::set<std::string> seen;
        for (const auto &entry : sets->array()) {
            const auto field = [&](const char *name) {
                const auto value = entry.find(name);
                return value && value->isString() ? value->string() : std::string{};
            };
            const auto id = field("id"), size = field("size"), checksum = field("checksum");
            const auto game = field("gameId"), version = field("version"), format = field("format");
            std::uint64_t bytes = 0;
            const auto end = size.data() + size.size();
            const auto parsed = std::from_chars(size.data(), end, bytes);
            const auto first = version.find('.'), last = version.rfind('.');
            if (id.empty() || id.size() > 255 ||
                id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") != std::string::npos ||
                grants.pins.count(id) || !seen.insert(id).second ||
                parsed.ec != std::errc{} || parsed.ptr != end || !bytes || bytes > (128ull << 30) ||
                checksum.size() != 64 || checksum.find_first_not_of("0123456789abcdef") != std::string::npos ||
                game.empty() || game.size() > 64 || game.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") != std::string::npos ||
                version.size() > 32 || version.find_first_not_of("0123456789.") != std::string::npos ||
                first == std::string::npos || !first || first + 1 >= last || last + 1 >= version.size() ||
                version.find('.', first + 1) != last || (format != "legacy" && format != "zip")) return {};
            const auto key = std::make_pair(std::wstring(game.begin(), game.end()), std::wstring(version.begin(), version.end()));
            if (!grants.romsets.emplace(key, GameFiles::RomSet{
                    std::wstring(id.begin(), id.end()), bytes, checksum, format == "legacy"}).second) return {};
        }
    }
    grants.verified = true;
    return grants;
}

inline json::Value readGrants(Session &session, const wchar_t *route) {
    json::Value document;
    std::wstring error;
    const auto account = session.account();
    if (!account.signedIn || !session.getJson(std::wstring(kGatewayUrl) + route, &document, &error) ||
        session.account().name != account.name) return {};
    return document;
}

inline Grants systemGrants(Session &session) { return parseGrants(readGrants(session, L"systems"), "systems"); }
inline GameFiles gameFiles(Session &session) { return parseGameFiles(readGrants(session, L"game-files")); }
} // namespace kiki::native::google_drive
