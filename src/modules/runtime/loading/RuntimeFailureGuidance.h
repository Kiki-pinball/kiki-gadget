#pragma once

#include <string>

namespace kiki::native::runtime_failure_guidance {

enum class Category {
    HostGraphicsBackend,
    UnsupportedMachineProfile,
    IncompleteGuestExtraction,
    Other,
};

Category categorizeRuntimeStartFailure(const std::wstring &detail);

}  // namespace kiki::native::runtime_failure_guidance
