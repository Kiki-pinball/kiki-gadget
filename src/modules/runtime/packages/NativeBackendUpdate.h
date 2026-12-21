#pragma once
#include "NativeGamePackage.h"
#include "core/SignedUpdateContract.h"
#include "modules/updates/download/UpdateProgress.h"

namespace kiki::native::systems {
// Called only after the publisher signature is verified. Replace the in-memory
// snapshot with authorized offers, or clear it when access changes.
bool rememberNativeBackendOffers(const std::filesystem::path &dataRoot,
    const std::vector<update::NativeBackend> &offers, std::wstring *error);
// Read only a binding for this exact installation. An absent receipt is
// distinct from a known publisher revision or an unrecognized local package.
std::string boundBackendManifest(const std::filesystem::path &root,
    const NativeGamePackage &game, bool checkFiles = false);
// False reports an actual update failure. handled=false retains the legacy
// migration path or a custom backend that the publisher does not own.
bool preparePublishedNativeBackend(const std::filesystem::path &dataRoot,
    NativeGamePackage *game, bool *handled, std::wstring *error, const std::string &expectedManifest = {},
    ComponentUpdate mode = ComponentUpdate::Automatic, const update_progress::Notify &progress = {});
bool refreshPublishedSystemPackage(const std::filesystem::path &dataRoot,
    bool *handled, std::wstring *error, const std::string &expectedManifest = {},
    ComponentUpdate mode = ComponentUpdate::Automatic, const std::string &expectedBuild = {},
    const update_progress::Notify &progress = {});
}
