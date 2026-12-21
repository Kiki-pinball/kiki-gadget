#include "WorkspaceWindowTitle.h"

namespace kiki::native::workspace_title {

std::wstring_view shortTitle(Role role) {
    switch (role) {
        case Role::TableWorkshop: return L"Table Guidance";
        case Role::RomTest: return L"ROM Test";
        case Role::TinkeringLab: return L"Tinkering Lab";
        // The interactive switch matrix is distinct from the playfield
        // Switch Reference. Other views follow the service manual headings.
        case Role::SwitchHistory: return L"Switch history";
        case Role::Switches: return L"Switch Matrix";
        case Role::Lights: return L"Light Reference";
        // "Topper test" keeps the ROM-session diagnostic apart from the
        // launchpad's Topper media button.
        case Role::Topper: return L"Topper test";
        case Role::Expression: return L"Expression Lighting";
        case Role::DeviceInventory: return L"Device Inventory";
        case Role::Mechanisms: return L"Driver Reference";
        case Role::Charts: return L"Charts";
        case Role::Playtests: return L"Playtests";
        case Role::SecondDisplay: return L"Second Screen";
        case Role::GuestSystem: return L"Guest System";
        case Role::LedReplay: return L"LED Replay";
        case Role::LiveLog: return L"Live Log";
        case Role::InsiderConnected: return L"Insider Connected";
        case Role::InsiderConnectedPlayers:
            return L"Insider Connected Players";
    }
    return L"Kiki";
}

std::wstring taskbarTitle(Role role, std::wstring_view selectedGameTitle) {
    if (selectedGameTitle.empty()) return std::wstring(shortTitle(role));
    if (role != Role::RomTest && role != Role::SecondDisplay)
        return std::wstring(shortTitle(role)) + L" \u00b7 " + std::wstring(selectedGameTitle);
    const std::wstring_view suffix =
        role == Role::SecondDisplay ? L" \u00b7 second screen"
                                    : L" \u00b7 ROM test";
    return std::wstring(selectedGameTitle) + std::wstring(suffix);
}

}  // namespace kiki::native::workspace_title
