#pragma once

#include "RawImageExtraction.h"
#include "../archive/rom_set/VpmuLibraries.h"
#include <cstdint>
#include <filesystem>
#include <vector>

namespace kiki::native::vpmu_support {

// Both editions share one per-user cache. Probing it never uses the network.
std::filesystem::path cachePath();
std::wstring cached(const std::filesystem::path &file);

using Prefix = std::vector<std::uint8_t>;
bool readLibrary(const std::wstring &path, const rom_set::GuestLibrary &lib,
                 Prefix &bytes, bool followLinks);
using Fetch = std::function<bool(Prefix &, const extract::ProgressCallback &, std::wstring &)>;
bool fetchPrefix(Prefix &bytes, const extract::ProgressCallback &progress, std::wstring &error);

// Called by an active VPMU import after local sources have been exhausted.
bool acquire(const std::filesystem::path &file, const extract::ProgressCallback &progress,
             std::wstring &error, const Fetch &fetch = fetchPrefix);

}  // namespace kiki::native::vpmu_support
