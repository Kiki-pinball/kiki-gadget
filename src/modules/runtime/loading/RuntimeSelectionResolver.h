#pragma once

#include "../../configuration/setup/SetupLocations.h"
#include "RuntimeProbe.h"

#include <functional>
#include <string>
#include <vector>

namespace kiki::native::runtime_selection {

struct Attempt {
    std::wstring path;
    RuntimeProbe probe;
};

struct Resolution {
    RuntimeProbe probe;
    std::wstring selectedPath;
    std::vector<Attempt> attempts;
    bool changedSavedSelection = false;

    bool ready() const { return probe.ready; }
};

using ProbeRuntimeAtPath =
    std::function<RuntimeProbe(const std::wstring &path)>;

Resolution resolveConfiguredRuntime(
    const PortablePaths &paths,
    const setup_selections::Locations &locations,
    const ProbeRuntimeAtPath &probeRuntimeAtPath);

std::wstring attemptedRuntimeFailures(const Resolution &resolution);

}  // namespace kiki::native::runtime_selection
