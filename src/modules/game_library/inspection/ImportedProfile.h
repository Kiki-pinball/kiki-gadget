#pragma once
#include "RootInspection.h"
#include "platform/windows/PortableEnvironment.h"

namespace kiki::native::inspect {
// Call only after the game identity and runtime checks have passed.
inline bool canSelectImport(bool otherVersion, bool spike2, bool hasTable,
                            const std::wstring &profile, const std::wstring &scriptProfile,
                            const std::wstring &error) {
    return !otherVersion && error.empty() && (spike2 || !hasTable ||
        (!profile.empty() && _wcsicmp(profile.c_str(), scriptProfile.c_str()) == 0));
}

// Native inspection already verified the package. SPIKE 2 ZIPs skip this
// catalog probe and select a machine when the runtime opens the ROM.
template<class MachineCheck>
bool importedProfileSupported(const RootReport &root, const std::wstring &profile,
                              MachineCheck checkMachine) {
    if (root.kind != "native_system") return checkMachine();
    if (root.layoutStatus != "complete" || !root.digested ||
        root.identity.gameId.empty() || root.identity.version.empty()) return false;
    const auto expected = wide(root.identity.gameId + "/" + root.identity.version);
    return _wcsicmp(expected.c_str(), profile.c_str()) == 0;
}
} // namespace kiki::native::inspect
