#pragma once

#include "platform/windows/PortableEnvironment.h"
#include "modules/runtime/host/RuntimeSaveUpgrade.h"

#include <string>
#include <utility>
#include <vector>

namespace kiki::gadget_app {

// Published only by the current selection's worker. Messages and recovered
// identity changes are applied by the UI, never from the preparation thread.
struct SelectedGamePreparationResult {
    std::wstring request, statePath, profileId;
    kiki::native::LaunchSettings toolSettings;
    kiki::native::detail::SaveUpgradeReview saveReview;
    bool savesReady = false;
    bool needsSetup = false;
    std::wstring error;
    std::vector<std::wstring> messages, logLines;
    std::vector<std::pair<std::string, std::string>> recoveredIdentities;

    bool failed() const { return !savesReady && !needsSetup && !request.empty(); }
};

} // namespace kiki::gadget_app
