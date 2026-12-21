#pragma once

#include "ToolkitButtonPress.h"

#include <string>
#include <string_view>
#include <vector>

// Pure rules for the Toolkit's Playfield Tools button and the browser tool
// windows it owns. Window handles and dialogs stay in the application layer.
namespace kiki::native::playfield_tools {

inline constexpr char kInitialView[] = "lights";

// The main window keeps its name when the dropdown changes. Dedicated
// windows use the label of the view they host.
inline std::wstring windowTitle(std::string_view key) {
    if (key == "lights") return L"Light Tools";
    if (key == "switches") return L"Switch Reference";
    if (key == "mechanisms") return L"Mechanisms";
    if (key == "replay") return L"LED Replay";
    if (key == "editor") return L"Playfield Editor";
    if (key == "matrix") return L"Switch Matrix";
    if (key == "devices") return L"Device Inventory";
    return L"Playfield";
}

struct GroupWindow {
    bool ownedByPlayfieldTools = false;
    bool exists = false;  // created and not yet closed; hidden windows still exist
    bool visible = false;
    bool foreground = false;  // the window the user saw in front when pressing
};

enum class GroupToggle { HideOwned, ShowOwned, RaiseOwned, OpenPlayfield };

// Pressing Playfield Tools affects only the windows it created. With exactly
// one such window it follows the Toolkit press rule (ToolkitButtonPress.h):
// show it, bring it to the front, or hide it only when it is already in
// front. With several it hides them while any is visible and shows them while
// any exists hidden. A fresh window opens on Light Tools. Dedicated Toolkit
// windows such as Switch Matrix and Device Inventory never count.
inline GroupToggle groupToggle(const std::vector<GroupWindow> &windows) {
    int owned = 0;
    bool anyVisible = false;
    const GroupWindow *single = nullptr;
    for (const auto &window : windows) {
        if (!window.ownedByPlayfieldTools || !window.exists) continue;
        ++owned;
        single = &window;
        anyVisible = anyVisible || window.visible;
    }
    if (owned == 0) return GroupToggle::OpenPlayfield;
    if (owned == 1) {
        switch (toolkit_button::press(1, single->visible, single->foreground)) {
            case toolkit_button::Press::Show: return GroupToggle::ShowOwned;
            case toolkit_button::Press::BringToFront: return GroupToggle::RaiseOwned;
            case toolkit_button::Press::Hide: return GroupToggle::HideOwned;
            case toolkit_button::Press::ToggleGroup: break;
        }
    }
    return anyVisible ? GroupToggle::HideOwned : GroupToggle::ShowOwned;
}

}  // namespace kiki::native::playfield_tools
