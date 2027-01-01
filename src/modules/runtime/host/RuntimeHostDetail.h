#pragma once
#include "SystemSession.h"

#include "RuntimeHost.h"

#include <objidl.h>

#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace kiki::native::detail {

// Original Kiki avatars use resources. Local additions carry the PNG itself.
struct EmbeddedInsiderAvatar {
    std::string name;
    unsigned resourceId;
    std::string sha256;
    std::string cachedPng{};
};

bool parseEmbeddedInsiderAvatarCatalog(std::string_view catalog,
                                       std::vector<EmbeddedInsiderAvatar> *avatars,
                                       std::wstring *error = nullptr);
// Only fill missing files. Existing player artwork takes precedence.
bool provisionInsiderAvatars(HINSTANCE instance, const std::wstring &statePath,
                             unsigned *written, std::wstring *error,
                             const std::wstring &dataRoot = {});
bool availableInsiderAvatars(HINSTANCE instance, const std::wstring &dataRoot,
                             const std::wstring &statePath,
                             std::vector<EmbeddedInsiderAvatar> *avatars, std::wstring *error);
IStream *openInsiderAvatarStream(HINSTANCE instance, const EmbeddedInsiderAvatar &avatar);
// The embedded gallery rows, for UI that lets a player pick an avatar.
bool embeddedInsiderAvatars(HINSTANCE instance,
                            std::vector<EmbeddedInsiderAvatar> *avatars,
                            std::wstring *error = nullptr);
// A read-only stream over one embedded avatar PNG (for GDI+); the caller
// releases it. Null when the resource is missing.
IStream *openEmbeddedInsiderAvatarStream(HINSTANCE instance,
                                         unsigned resourceId);
// True for a six-digit RRGGBB hex color.
bool insiderColorIsHex(std::string_view color);
// Writes <state>/local_ic/player_profile.conf, the runtime's offline Insider
// Connected server's complete active-player selection (UUID, display name,
// avatar gallery stem, and RRGGBB color). Invalid values are written empty so
// the server falls back to its defaults.
bool writeInsiderPlayerProfile(const std::wstring &statePath,
                               const std::string &playerUuid,
                               const std::string &playerName,
                               const std::string &avatar,
                               const std::string &color, std::wstring *error);
// Installs a player-agnostic reference to Gadget's authoritative player JSON.
// Once configured, legacy per-game profile writes become no-ops.
bool configureSharedPlayerStore(const std::wstring &statePath,
                                const std::wstring &playerStorePath, std::wstring *error);
// Repairs existing Gadget-owned references only; does not seed or migrate saves.
bool reconnectCentralGameData(const std::wstring &statePath,
                              const std::wstring &dataRoot, std::wstring *error);

bool resolveRuntimeApi(HMODULE library, RuntimeApi *api,
                       std::wstring *missingSymbol);
std::wstring findRuntime(const PortablePaths &paths,
                         const std::wstring &requestedPath,
                         const std::wstring &vpxExecutable);
std::wstring fileNameOf(const std::wstring &path);
bool ensureDirectory(const std::wstring &path, std::wstring *error);
bool runtimeRootIsDirectoryLink(const std::wstring &path);
bool pathsOverlap(const std::wstring &leftPath, const std::wstring &rightPath);
bool seedStateNamespaces(const std::wstring &sysroot, bool compact,
                         const std::wstring &state,
                         std::wstring *error);
bool inspectStateDirectory(const std::wstring &base,
                           const std::filesystem::path &relative,
                           bool *exists, std::wstring *error);
// A Stern system root a game can start on: an extracted folder, or a
// self-contained ROM set holding the root under root/.
struct SternRootInfo {
    bool usesSet = false;
    std::uint8_t elfClass = 0;
    std::uint16_t elfMachine = 0;
    bool compact = false;
};
bool sternSystemRootPresent(const std::wstring &sysroot, SternRootInfo *info = nullptr);
// Prepares VPX saves before IC metadata is installed. Existing namespaces are
// preserved.
bool prepareGameState(const std::wstring &sysroot, const std::wstring &state,
                       const std::wstring &profile, std::wstring *error);
// Launch preparation keeps unreviewed progress migration best-effort. Required
// runtime namespaces, identity and interrupted recovery remain checked.
bool prepareGameStateForLaunch(const std::wstring &sysroot, const std::wstring &state,
                              const std::wstring &profile, std::wstring *error,
                              std::wstring *progressNotice = nullptr,
                              const SternRootInfo *root = nullptr);
// Copies the nearest older same-model version into a missing destination.
bool carryForwardGameSave(const std::wstring &state, const std::wstring &profile,
                          std::wstring *error);
// GAME/VERSION -> game-version, the plugin's installation id (game part
// lower-cased); false with a message for anything but that exact form.
bool installationIdFromProfileId(const std::wstring &profileId,
                                 std::string *installationId,
                                 std::wstring *error);
// Writes <state>\.kiki-state-v1 (format=1, installation_id=<id>) when it is
// absent, the marker the VPX plugin keys a state to. Pass the canonical
// runtime profile id. False, with a message, when the marker names another
// installation or cannot be written; the caller decides whether that matters.
bool ensureStateIdentityMarker(const std::wstring &statePath,
                               const std::wstring &profileId,
                               std::wstring *error);
bool hashFileSha256(const std::wstring &path, std::string *digest,
                    std::wstring *error);
std::wstring driverKind(std::uint32_t kind);
std::wstring lampKind(std::uint32_t kind);
std::wstring guestThreadState(std::uint32_t state);
std::wstring guestThreadWaitReason(std::uint32_t reason);

template <std::size_t Capacity>
std::wstring fixedWide(const char (&value)[Capacity]) {
    const std::size_t length = strnlen(value, Capacity);
    return wide(std::string(value, length));
}

}  // namespace kiki::native::detail
