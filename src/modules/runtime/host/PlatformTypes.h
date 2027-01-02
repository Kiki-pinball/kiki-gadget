#pragma once

#include <cstdint>
#include <string_view>

// Descriptor types filled by the build's selected TargetPlatforms.h.
namespace kiki::native::card {
struct CardFormat {
    std::string_view platform;
    std::wstring_view label;
    std::string_view abi;
    unsigned elfClass;
    unsigned elfMachine;
    std::wstring_view filenameMarker{};
};
}  // namespace kiki::native::card

namespace kiki::native::linked {
struct Platform {
    uint32_t id;
    std::string_view name;
    std::wstring_view cpu;
    bool extraOptions = false;
};
}  // namespace kiki::native::linked
