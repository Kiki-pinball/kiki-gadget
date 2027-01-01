#pragma once
#include "RootInspection.h"
#include "platform/windows/PortableEnvironment.h"

namespace kiki::native::inspect {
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
