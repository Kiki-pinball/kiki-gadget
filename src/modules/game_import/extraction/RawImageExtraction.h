#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace kiki::native::extract {

// Shared by optional package installers and the folder extraction tests.
struct Result {
    // Nonempty on failure when completed stages remain available for retry.
    std::wstring recoveryDirectory;
    std::string gameDirectory;
    std::uint64_t files = 0;
    std::uint64_t directories = 0;
    std::uint64_t symlinks = 0;
    std::uint64_t bytes = 0;
};

struct AllResult {
    std::uint64_t partitions = 0;
    std::uint64_t skipped = 0;
    std::uint64_t files = 0;
    std::uint64_t directories = 0;
    std::uint64_t symlinks = 0;
    std::uint64_t bytes = 0;
};

struct Progress {
    unsigned percent = 0;
    std::wstring phase;
    std::wstring currentFile;
};

using ProgressCallback = std::function<bool(const Progress &progress)>;

// Diagnostics only. Each partition is exported separately.
bool extractAllRaw(const std::wstring &imagePath,
                   const std::wstring &destination,
                   const std::wstring &keyPath, AllResult *result,
                   std::wstring *error = nullptr);

}  // namespace kiki::native::extract
