#pragma once
#include <cstdint>

// The runtime build this host was compiled for. Both values change with
// runtime builds, so only the source Engine.cmake generates for them
// (KikiEngineBuild.cpp) defines them, and a new runtime recompiles nothing
// else. A program that uses them without linking that source fails to link.
namespace kiki::engine {
extern const char buildId[];
extern const std::uint32_t buildProfiles;
}
