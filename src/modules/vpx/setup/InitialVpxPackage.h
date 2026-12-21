#pragma once

#include <cstdint>
#include <string>

namespace kiki::native::initial_vpx_package {

struct Candidate {
    std::wstring fileId;
    std::wstring fileName;
    std::wstring downloadUrl;
    std::uint64_t revision = 0;
};

}  // namespace kiki::native::initial_vpx_package
