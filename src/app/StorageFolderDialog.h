#pragma once

#include <windows.h>
#include <functional>
#include <string>

namespace kiki::gadget_app::storage_dialog {

struct Locations {
    std::wstring roms, saves;
    bool moveExisting = false;
};

using Browse = std::function<std::wstring(HWND, const wchar_t *, const std::wstring &)>;
bool show(HWND owner, const std::wstring &palette, bool firstSetup, Locations &locations, const Browse &browse);

} // namespace kiki::gadget_app::storage_dialog
