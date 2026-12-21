#pragma once
#include "NativeGamePackage.h"

namespace kiki::native::systems {
// Requested updates can replace local adapters using a compatible signed
// recipe. Launch-time preparation preserves local overrides and saved state.
bool prepareNativeLaunchComponents(const std::filesystem::path &dataRoot,
    const std::filesystem::path &newBundle, NativeGamePackage *game, std::wstring *error,
    const NativeFileVerifier &verify = {}, ComponentUpdate mode = ComponentUpdate::Automatic);
// Legacy profiles still need a missing-game diagnostic when their data is absent.
bool usesNativeTableLaunch(const std::wstring &profile);
// Private ABI-specific record consumed by the existing VPX system contract.
// The caller supplies the table's save path; no table INI or game file is edited.
// An optional legacy table path creates its missing local binding for later VPX
// launches outside this app. Existing explicit bindings are preserved.
bool prepareNativeTableLaunch(const std::filesystem::path &dataRoot,
    const std::filesystem::path &gameRoot, const std::wstring &profile,
    const std::filesystem::path &stateRoot, std::filesystem::path *record,
    std::wstring *error, const std::filesystem::path &table = {},
    const std::filesystem::path &systemsRoot = {}, bool *toolkit = nullptr);
}
