#pragma once
#include "../host/SystemSession.h"
#include <filesystem>
#include <functional>

namespace kiki::native::systems {
// Local, self-contained game payload. Imports use the existing transactional
// .kiki-rom installer; saved state and per-run files live outside this root.
struct NativeGamePackage {
    std::string gameId, version, title, payload, payloadHash, networkPolicy;
    SystemLaunch launch;
    // A split game carries no executable path. Resolve its exact installed
    // profile only at launch, against the selected VPX installation.
    bool installedSystem = false;
    bool toolkit = true;
};
bool resolveInstalledSystem(const std::filesystem::path &systemsRoot, NativeGamePackage *game,
                            std::wstring *error);
bool hasNativeGame(const std::filesystem::path &root);
// Direct user requests may switch away from local adapters. Launches never
// implicitly authorize replacing a file changed outside the installer.
enum class ComponentUpdate { Automatic, Requested };
using NativeFileVerifier = std::function<bool(const std::filesystem::path &, const std::string &, std::wstring *)>;
// hashes=false reads launch metadata and required entry paths only. hashes=true
// performs the full file inventory/content verification for install or repair.
bool inspectNativeGame(const std::filesystem::path &root, bool hashes,
                       NativeGamePackage *package, std::wstring *error,
                       const NativeFileVerifier &verify = {});
}
