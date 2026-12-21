#pragma once

#include "DeviceActivity.h"
#include "modules/runtime/sessions/remote/RemoteSession.h"
#include "modules/runtime/host/RuntimeHostTypes.h"

#include <map>
#include <set>

namespace kiki::native::browser_diagnostics {

// Value snapshot only. The encoder may run on a worker without a runtime,
// application state, or window. All session/input ownership stays on the UI.
struct Frame {
    remote::Snapshot devices;
    std::vector<RuntimeSwitchState> switches;
    device_activity::Tracker activity;
    std::map<std::wstring, std::wstring> bindings;
    std::set<std::wstring> held;
    std::string token, view, gameId, replay;
    std::wstring switchStatus, inventoryStatus;
    std::uint64_t now = 0;
    bool historyVisible = false;
    bool remote = false, controllable = false, matchingGame = false;
};

std::string encode(const Frame &frame);

}  // namespace kiki::native::browser_diagnostics
