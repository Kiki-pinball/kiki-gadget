#pragma once

#include <string>
#include <string_view>

namespace kiki::native::workspace_title {

enum class Role {
    TableWorkshop,
    RomTest,
    TinkeringLab,
    Switches,
    SwitchHistory,
    Lights,
    Topper,
    Expression,
    DeviceInventory,
    Mechanisms,
    Charts,
    Playtests,
    SecondDisplay,
    GuestSystem,
    LedReplay,
    LiveLog,
    InsiderConnected,
    InsiderConnectedPlayers,
};

std::wstring_view shortTitle(Role role);
std::wstring taskbarTitle(Role role, std::wstring_view selectedGameTitle);

}  // namespace kiki::native::workspace_title
