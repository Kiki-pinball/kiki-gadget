#pragma once

#include <string>

namespace kiki::native {

struct RuntimeProbe {
    bool ready = false;
    std::wstring path;
    std::wstring detail;
    bool spike2RomSets = false;
    bool extendedRomSets = false;
    bool deepValidated = false;

    // Only share a deep probe within the launch that performed it.
    bool validatedFor(const std::wstring &candidate) const {
        return ready && deepValidated && !path.empty() && path == candidate;
    }
};

}  // namespace kiki::native
