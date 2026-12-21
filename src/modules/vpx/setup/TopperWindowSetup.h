#pragma once

#include <string>

/* Gadget's control over VPX's own [Topper] output window in VPinballX.ini.
 * The window is what the Kiki plugin's topper renderer draws into, and VPX
 * ships with it disabled, so Gadget offers one visible switch. Geometry the
 * user has customized is never rewritten. */
namespace kiki::native::vpxsetup {

/* TopperOutput: 0 disabled, 1 floating window, 2 embedded in the playfield
 * window. Enabled means any non-zero mode. */
bool topperWindowEnabled(const std::wstring &vpxIniPath);

/* Turns the window on as a floating window when it is off, leaving an
 * already chosen non-zero mode (for example embedded) alone, and seeds a
 * small default position and size only for keys that are blank or absent. */
bool enableTopperWindow(const std::wstring &vpxIniPath, std::wstring *error);

bool disableTopperWindow(const std::wstring &vpxIniPath, std::wstring *error);

}  // namespace kiki::native::vpxsetup
