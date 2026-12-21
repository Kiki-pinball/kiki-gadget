#pragma once

#include "../../../platform/windows/PortableEnvironment.h"

#include <cstdint>
#include <string>

namespace kiki::native {

struct RuntimeRunEvidence {
    std::wstring directory;
    std::int64_t startedAtMs = 0;
    bool startupCompleted = false;
};

bool prepareRuntimeRunEvidence(const std::wstring &directory,
                               const LaunchSettings &settings,
                               const std::wstring &canonicalProfileId,
                               std::uint32_t platform,
                               std::int64_t startedAtMs,
                               std::wstring *error = nullptr);

bool writeRuntimeRunSummary(const RuntimeRunEvidence &run,
                            bool runtimeFailed, bool shutdownFailed);

}  // namespace kiki::native
