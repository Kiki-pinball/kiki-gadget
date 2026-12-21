#pragma once

#include <functional>
#include <string>

namespace kiki::native::log_locations {

// Resolves where Kiki run logs actually live, following the runtime's
// established conventions instead of inventing gadget-specific locations.

// The VPX preferences folder is where VPinballX.ini lives: the VPX
// executable's own directory for a portable install (VPinballX.ini beside
// the executable), otherwise "<appDataDirectory>\VPinballX\10.9", the
// versioned roaming folder VPX 10.9 keeps its settings in. Inputs are
// injected (a file-existence callback) so the resolution stays
// unit-testable without a real VPX installation. Returns "" when neither
// location can be resolved.
std::wstring vpxPreferencesDirectory(
    const std::wstring &vpxExecutableDirectory,
    const std::wstring &appDataDirectory,
    const std::function<bool(const std::wstring &)> &fileExists);

// The VPX plugin writes run logs to "<base>\run", where the base is
// [Plugin.Kiki] DebugPath from the table's sidecar INI (absolute used as-is,
// relative resolved against the VPX preferences folder) or, when unset,
// "<preferences folder>\kiki". Returns "" when no base can be resolved.
std::wstring vpxRunDirectory(
    const std::wstring &tableIniText,
    const std::wstring &vpxExecutableDirectory,
    const std::wstring &appDataDirectory,
    const std::function<bool(const std::wstring &)> &fileExists);

// Select this profile's newest VPX session, falling back to the legacy run root.
std::wstring vpxSessionDirectory(const std::wstring &runRoot,
                                 const std::wstring &profileId);
// Atomically reserves a fresh directory, even for multiple starts in one millisecond.
std::wstring createRunDirectory(const std::wstring &runsRoot);
// Copies an existing PID-matched host dump newer than this session's manifest.
// Does not configure Windows crash handling or delete the original dump.
bool collectExistingCrashDump(const std::wstring &runDirectory,
                              const std::wstring &dumpDirectory);

// Local Test Boot run logs live in "<state-parent>\runs\<game>\<version>",
// the runtime's state-derived run-archive convention; state-parent is the
// parent of the session's writable state directory. Profile IDs look like
// "GAME_ID/1.0.0". Both halves are sanitized into path segments.
// Returns "" when the state directory or game identity is missing.
std::wstring localRunsRoot(const std::wstring &stateDirectory,
                           const std::wstring &profileId);

// The newest timestamped run directory under a runs root, or "" when none
// exists. Run names sort chronologically, so the newest run is the
// lexicographically greatest subdirectory.
std::wstring newestRunDirectory(const std::wstring &runsRoot);

}  // namespace kiki::native::log_locations
