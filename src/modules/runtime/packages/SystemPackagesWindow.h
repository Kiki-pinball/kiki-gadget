#pragma once
#include <windows.h>
#include <filesystem>
#include <string>

namespace kiki::native::systems {
// One package-management window; the store is selected by Gadget, never a DLL picker.
HWND showPackages(HWND owner, const std::filesystem::path &store,
                  const std::wstring &palette, bool visible = true);
}
