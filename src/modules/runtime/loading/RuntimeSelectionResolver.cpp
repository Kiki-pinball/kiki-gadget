#include "RuntimeSelectionResolver.h"

namespace kiki::native::runtime_selection {

Resolution resolveConfiguredRuntime(
    const PortablePaths &paths,
    const setup_selections::Locations &locations,
    const ProbeRuntimeAtPath &probeRuntimeAtPath) {
    Resolution result;
    if (!probeRuntimeAtPath) return result;
    for (const std::wstring &path :
         setup_selections::runtimeLibraryCandidatesForConfiguredUse(
             paths, locations)) {
        RuntimeProbe probe = probeRuntimeAtPath(path);
        result.attempts.push_back({path, probe});
        if (!probe.ready) continue;
        result.probe = probe;
        result.selectedPath = probe.path.empty() ? path : probe.path;
        result.changedSavedSelection =
            _wcsicmp(result.selectedPath.c_str(),
                     locations.selectedRuntimeLibrary.c_str()) != 0;
        return result;
    }
    if (!result.attempts.empty()) result.probe = result.attempts.front().probe;
    return result;
}

std::wstring attemptedRuntimeFailures(const Resolution &resolution) {
    std::wstring detail;
    for (const Attempt &attempt : resolution.attempts) {
        if (attempt.probe.ready) continue;
        if (!detail.empty()) detail += L"\r\n";
        detail += attempt.path + L": " + attempt.probe.detail;
    }
    return detail;
}

}  // namespace kiki::native::runtime_selection
