#pragma once

#include <string>

namespace kiki::native::vpxsetup {

/* The command line Gadget hands VPX 10.9.0 for a table. The frontend-style
 * "-play" starts the player directly, but VPX launched that way never opens
 * its editor, so the D debug window and the Live Editor are unreachable.
 * Table authors need "-edit": the table opens in the VPX editor, F5 plays
 * it, and the full debugger is available. */
inline std::wstring vpxLaunchCommandLine(const std::wstring &executable,
                                         const std::wstring &tableFile,
                                         bool editorLaunch,
                                         const std::wstring &options = {}) {
    return L"\"" + executable + L"\"" + options +
           (editorLaunch ? L" -edit \"" : L" -play \"") + tableFile +
           L"\"";
}

}  // namespace kiki::native::vpxsetup
