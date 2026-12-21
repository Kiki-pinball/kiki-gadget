#pragma once

// Pure rule for what a Toolkit button press does to the window it manages.
// Window handles, activation history, and Z-order stay in the application
// layer; this only decides.
namespace kiki::native::toolkit_button {

enum class Press {
    // The window is hidden, or not yet created: show it in front.
    Show,
    // The window is open but behind other windows: bring it to the front and
    // leave it open.
    BringToFront,
    // The window is open and already in front: hide it.
    Hide,
    // The button manages several open windows: keep that group's own toggle.
    ToggleGroup,
};

// openWindows counts the windows the button currently manages (created and
// not closed, hidden ones included). visible and foreground describe that one
// window when there is exactly one, and are ignored for a group. A press
// finds a buried window instead of hiding it, so the user never has to wonder
// whether a tool is already open somewhere behind the others.
inline Press press(int openWindows, bool visible, bool foreground) {
    if (openWindows > 1) return Press::ToggleGroup;
    if (!visible) return Press::Show;
    return foreground ? Press::Hide : Press::BringToFront;
}

}  // namespace kiki::native::toolkit_button
