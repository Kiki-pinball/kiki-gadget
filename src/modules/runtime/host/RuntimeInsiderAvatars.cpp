#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "RuntimeHostDetail.h"
#include "RuntimeFileSupport.h"
#include "insider/InsiderAvatarsIndex.h"
#include "../../../platform/windows/CentralDataRoot.h"

#include <shlwapi.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace kiki::native::detail {
namespace {

constexpr unsigned kAvatarCatalogResourceId = 6000;

const BYTE *resourceBytes(HINSTANCE instance, unsigned resourceId,
                          DWORD *size) {
    const HRSRC resource = FindResourceW(
        instance, MAKEINTRESOURCEW(resourceId), MAKEINTRESOURCEW(10));
    if (!resource) return nullptr;
    const HGLOBAL loaded = LoadResource(instance, resource);
    if (!loaded) return nullptr;
    *size = SizeofResource(instance, resource);
    return static_cast<const BYTE *>(LockResource(loaded));
}

bool readUnsigned(std::string_view value, unsigned *result) {
    try {
        size_t used = 0;
        const unsigned long parsed = std::stoul(std::string(value), &used);
        if (used != value.size() ||
            parsed > std::numeric_limits<unsigned>::max()) return false;
        *result = static_cast<unsigned>(parsed);
        return true;
    } catch (const std::exception &) {
        return false;
    }
}

bool safeAvatarName(std::string_view name) {
    if (name.empty() || name.size() > 64) return false;
    for (const char c : name) {
        const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                        (c >= '0' && c <= '9') || c == '-' || c == '_';
        if (!ok) return false;
    }
    return true;
}

bool hexDigest(std::string_view value) {
    if (value.size() != 64) return false;
    for (const char c : value) {
        const bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        if (!ok) return false;
    }
    return true;
}

}  // namespace

bool parseEmbeddedInsiderAvatarCatalog(std::string_view catalog,
                                       std::vector<EmbeddedInsiderAvatar> *avatars,
                                       std::wstring *error) {
    if (!avatars) {
        if (error) *error = L"Insider avatar catalog destination is missing.";
        return false;
    }
    avatars->clear();
    constexpr std::string_view header = "name\tresource\tsha256\n";
    if (catalog.substr(0, header.size()) != header) {
        if (error)
            *error = L"The embedded Insider avatar catalog has an unsupported format.";
        return false;
    }
    catalog.remove_prefix(header.size());
    while (!catalog.empty()) {
        const size_t newline = catalog.find('\n');
        std::string_view line = catalog.substr(0, newline);
        catalog = newline == std::string_view::npos
            ? std::string_view{} : catalog.substr(newline + 1);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (line.empty()) continue;
        const size_t first = line.find('\t');
        const size_t second = first == std::string_view::npos
            ? std::string_view::npos : line.find('\t', first + 1);
        unsigned resourceId = 0;
        if (first == std::string_view::npos || second == std::string_view::npos ||
            !safeAvatarName(line.substr(0, first)) ||
            !readUnsigned(line.substr(first + 1, second - first - 1),
                          &resourceId) ||
            !resourceId || !hexDigest(line.substr(second + 1))) {
            if (error)
                *error = L"The embedded Insider avatar catalog contains an invalid row.";
            avatars->clear();
            return false;
        }
        avatars->push_back({std::string(line.substr(0, first)), resourceId,
                            std::string(line.substr(second + 1))});
    }
    if (avatars->empty()) {
        if (error) *error = L"The embedded Insider avatar catalog is empty.";
        return false;
    }
    if (error) error->clear();
    return true;
}

bool embeddedInsiderAvatars(HINSTANCE instance,
                            std::vector<EmbeddedInsiderAvatar> *avatars,
                            std::wstring *error) {
    if (!avatars) {
        if (error) *error = L"Insider avatar catalog destination is missing.";
        return false;
    }
    avatars->clear();
    DWORD catalogSize = 0;
    const BYTE *catalogBytes =
        resourceBytes(instance, kAvatarCatalogResourceId, &catalogSize);
    if (!catalogBytes && !FindResourceW(instance, MAKEINTRESOURCEW(kAvatarCatalogResourceId), MAKEINTRESOURCEW(10))) {
        if (error) error->clear();
        return true;
    }
    if (!catalogBytes || !catalogSize) {
        if (error) *error = L"No Insider avatar gallery is embedded.";
        return false;
    }
    return parseEmbeddedInsiderAvatarCatalog(
        std::string_view(reinterpret_cast<const char *>(catalogBytes),
                         catalogSize),
        avatars, error);
}

IStream *openEmbeddedInsiderAvatarStream(HINSTANCE instance,
                                         unsigned resourceId) {
    DWORD size = 0;
    const BYTE *bytes = resourceBytes(instance, resourceId, &size);
    if (!bytes || !size) return nullptr;
    return SHCreateMemStream(bytes, size);
}

static bool collectInsiderAvatars(HINSTANCE instance, const std::wstring &dataRoot,
                                  const std::wstring &statePath, bool missingOnly,
                                  std::vector<EmbeddedInsiderAvatar> *avatars, std::wstring *error) {
    namespace fs = std::filesystem;
    if (!embeddedInsiderAvatars(instance, avatars, error)) return false;
    const auto cache = insider_artwork::directory(dataRoot.empty() ? centralDataRoot() : dataRoot,
                                                   insider_artwork::Kind::Avatars);
    const auto existing = fs::path(statePath) / L"local_ic/avatars";
    std::error_code ec;
    const bool hasState = !statePath.empty() && fs::is_directory(existing, ec);
    const bool hasCache = fs::is_directory(cache, ec);
    if (!hasCache && (missingOnly || !hasState)) return true;
    for (const auto &asset : insider_artwork::kAvatars) {
        // The picker needs the PNGs. Launch provisioning only fills gaps,
        // so leave installed images alone before opening cached PNGs.
        if (missingOnly && hasState &&
            fs::is_regular_file(existing / (wide(std::string(asset.key)) + L".png"), ec))
            continue;
        std::string bytes;
        if ((!missingOnly && hasState && insider_artwork::readPng(existing / asset.cache, &bytes, 512)) ||
            (hasCache && insider_artwork::readPng(cache / asset.cache, &bytes, 512)))
            avatars->push_back({std::string(asset.key), 0, {}, std::move(bytes)});
    }
    return true;
}

bool availableInsiderAvatars(HINSTANCE instance, const std::wstring &dataRoot,
                             const std::wstring &statePath,
                             std::vector<EmbeddedInsiderAvatar> *avatars, std::wstring *error) {
    return collectInsiderAvatars(instance, dataRoot, statePath, false, avatars, error);
}

IStream *openInsiderAvatarStream(HINSTANCE instance, const EmbeddedInsiderAvatar &avatar) {
    if (avatar.resourceId) return openEmbeddedInsiderAvatarStream(instance, avatar.resourceId);
    if (avatar.cachedPng.empty()) return nullptr;
    return SHCreateMemStream(reinterpret_cast<const BYTE *>(avatar.cachedPng.data()),
                             static_cast<UINT>(avatar.cachedPng.size()));
}

bool insiderColorIsHex(std::string_view color) {
    if (color.size() != 6) return false;
    for (const char c : color) {
        const bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
                        (c >= 'A' && c <= 'F');
        if (!ok) return false;
    }
    return true;
}

bool canonicalPlayerUuid(std::string_view uuid) {
    if (uuid.size() != 36) return false;
    for (size_t index = 0; index < uuid.size(); ++index) {
        const char c = uuid[index];
        if (index == 8 || index == 13 || index == 18 || index == 23) {
            if (c != '-') return false;
        } else if (!((c >= '0' && c <= '9') ||
                     (c >= 'a' && c <= 'f') ||
                     (c >= 'A' && c <= 'F'))) {
            return false;
        }
    }
    return true;
}

bool safePlayerName(std::string_view name) {
    if (name.empty() || name.size() >= 128 ||
        name.find_first_of("\r\n\0", 0, 3) != std::string_view::npos)
        return false;
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, name.data(),
                               static_cast<int>(name.size()), nullptr, 0) > 0;
}

bool writeInsiderPlayerProfile(const std::wstring &statePath,
                               const std::string &playerUuid,
                               const std::string &playerName,
                               const std::string &avatar,
                               const std::string &color, std::wstring *error) {
    const std::wstring directory = joinPath(statePath, L"local_ic");
    std::error_code sharedError;
    const bool shared = std::filesystem::exists(
        std::filesystem::path(directory) / L"player_store.conf", sharedError);
    if (sharedError) {
        if (error) *error = L"The shared player-store setting could not be inspected.";
        return false;
    }
    if (shared) { if (error) error->clear(); return true; }
    if (!ensureDirectory(directory, error)) return false;
    const std::string text =
        "player1_uuid=" +
        (canonicalPlayerUuid(playerUuid) ? playerUuid : std::string()) +
        "\nplayer1_name=" +
        (safePlayerName(playerName) ? playerName : std::string()) +
        "\nplayer1_avatar=" +
        (safeAvatarName(avatar) ? avatar : std::string()) +
        "\nplayer1_color=" + (insiderColorIsHex(color) ? color : std::string()) +
        "\n";
    const std::filesystem::path target =
        std::filesystem::path(directory) / L"player_profile.conf";
    if (!writeFileReplacing(target,
                            reinterpret_cast<const BYTE *>(text.data()),
                            static_cast<DWORD>(text.size()), error))
        return false;
    if (error) error->clear();
    return true;
}

bool configureSharedPlayerStore(const std::wstring &statePath,
                                const std::wstring &playerStorePath, std::wstring *error) {
    if (statePath.empty() || playerStorePath.empty()) {
        if (error) *error = L"A game state and shared player store are required.";
        return false;
    }
    std::error_code ec;
    const auto store = std::filesystem::absolute(playerStorePath, ec).lexically_normal();
    if (ec) { if (error) *error = L"The shared player-store path is invalid."; return false; }
    const auto directory = joinPath(statePath, L"local_ic");
    if (!ensureDirectory(directory, error)) return false;
    const auto target = std::filesystem::path(directory) / L"player_store.conf";
    const auto text = utf8(store.generic_wstring());
    const bool exists = std::filesystem::exists(target, ec);
    if (ec) { if (error) *error = L"The shared player-store setting could not be inspected."; return false; }
    if (exists) {
        std::ifstream file(target, std::ios::binary);
        const std::string previous = trimDataReference(
            std::string((std::istreambuf_iterator<char>(file)), {}));
        if (!file.bad() && previous == text) { if (error) error->clear(); return true; }
        const bool reconnect = !file.bad() && replacesPortableDataReference(
            std::filesystem::path(wide(previous)), store, L"config/insider-connected-players.json");
        file.close();
        if (reconnect)
            return writeFileReplacing(target, reinterpret_cast<const BYTE *>(text.data()),
                                      static_cast<DWORD>(text.size()), error);
        if (error) *error = L"This game references a different player store. Its setting was preserved.";
        return false;
    }
    return writeFileReplacing(target, reinterpret_cast<const BYTE *>(text.data()),
                              static_cast<DWORD>(text.size()), error);
}

bool provisionInsiderAvatars(HINSTANCE instance, const std::wstring &statePath,
                             unsigned *written, std::wstring *error, const std::wstring &dataRoot) {
    if (written) *written = 0;
    std::vector<EmbeddedInsiderAvatar> avatars;
    if (statePath.empty()) {
        if (error) *error = L"A game state is required to prepare avatars.";
        return false;
    }
    if (!collectInsiderAvatars(instance, dataRoot, statePath, true, &avatars, error)) return false;
    if (avatars.empty()) return true;

    const std::wstring directory =
        joinPath(joinPath(statePath, L"local_ic"), L"avatars");
    if (!ensureDirectory(directory, error)) return false;

    for (const EmbeddedInsiderAvatar &avatar : avatars) {
        DWORD size = static_cast<DWORD>(avatar.cachedPng.size());
        const BYTE *bytes = avatar.resourceId
            ? resourceBytes(instance, avatar.resourceId, &size)
            : reinterpret_cast<const BYTE *>(avatar.cachedPng.data());
        if (!bytes || !size) {
            if (error)
                *error = L"Embedded Insider avatar is missing: " +
                         wide(avatar.name);
            return false;
        }
        const std::filesystem::path target =
            std::filesystem::path(directory) / (wide(avatar.name) + L".png");
        std::error_code failure;
        if (std::filesystem::is_regular_file(target, failure)) continue;
        if (failure && failure != std::errc::no_such_file_or_directory) {
            if (error) *error = L"Cannot inspect the existing avatar: " + wide(avatar.name);
            return false;
        }
        if (!writeFileReplacing(target, bytes, size, error)) return false;
        if (written) ++*written;
    }
    if (error) error->clear();
    return true;
}

}  // namespace kiki::native::detail
