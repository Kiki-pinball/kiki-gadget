#include "WorkspaceWindowOperations.h"
#include "platform/windows/style/Style.h"

namespace kiki::native::workspace {

int scaled(HWND window, int value) {
    return kiki::native::dpi_scaling::scaled(window, value);
}

const wchar_t *windowKey(Kind kind) {
    switch (kind) {
        case Kind::Rom: return L"rom";
        case Kind::Palette: return L"palette";
        case Kind::Switches: return L"switches";
        case Kind::Lights: return L"lights";
        case Kind::Topper: return L"topper";
        case Kind::Devices: return L"devices";
        case Kind::Mechanisms: return L"mechanisms";
        case Kind::Charts: return L"charts";
        case Kind::Playtests: return L"playtests";
        case Kind::SecondDisplay: return L"second-display";
        case Kind::Expression: return L"expression";
    }
    return L"window";
}

workspace_title::Role windowRole(Kind kind) {
    using Role = workspace_title::Role;
    switch (kind) {
        case Kind::Rom: return Role::RomTest;
        case Kind::Palette: return Role::TinkeringLab;
        case Kind::Switches: return Role::Switches;
        case Kind::Lights: return Role::Lights;
        case Kind::Topper: return Role::Topper;
        case Kind::Devices: return Role::DeviceInventory;
        case Kind::Mechanisms: return Role::Mechanisms;
        case Kind::Charts: return Role::Charts;
        case Kind::Playtests: return Role::Playtests;
        case Kind::SecondDisplay: return Role::SecondDisplay;
        case Kind::Expression: return Role::Expression;
    }
    return Role::TinkeringLab;
}

const wchar_t *windowTitle(Kind kind) {
    return workspace_title::shortTitle(windowRole(kind)).data();
}

bool usesPlayfieldView(Kind kind) {
    return kind == Kind::Switches || kind == Kind::Lights ||
           kind == Kind::Mechanisms;
}

// The ROM window and the second-display window both wear the native title bar
// and frame and paint their whole client area from a runtime display. Every
// other window is a tool window with the custom header chrome.
bool usesNativeFrame(Kind kind) {
    return kind == Kind::Rom || kind == Kind::SecondDisplay;
}

}  // namespace kiki::native::workspace
