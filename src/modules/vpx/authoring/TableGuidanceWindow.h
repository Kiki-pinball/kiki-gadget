#pragma once

#include "platform/windows/PortableEnvironment.h"

namespace kiki::native::table_authoring {

struct WindowContext {
    PortablePaths paths;
    std::wstring launchpadPalette = L"purple";
};

// Read-only player and author guidance, independent of the selected game.
void showWindow(HWND owner, HINSTANCE instance, const WindowContext &context);
void closeWindow();

}  // namespace kiki::native::table_authoring
