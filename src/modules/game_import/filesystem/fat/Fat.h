#pragma once

#include "../../images/CardSource.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace kiki::native::fat {

struct ExtractStats {
    std::uint64_t files = 0;
    std::uint64_t directories = 0;
    std::uint64_t bytes = 0;
};

using ExtractProgress = std::function<bool(
    std::wstring_view currentPath, const ExtractStats &stats)>;

struct RootEntry {
    std::wstring name;
    std::uint64_t size = 0;
    bool directory = false;
};

bool hasRootFile(const image::CardSource &imagePath, std::uint64_t partitionOffset,
                 std::uint64_t partitionBytes, std::wstring_view name,
                 std::wstring *error = nullptr);
bool listRoot(const image::CardSource &imagePath, std::uint64_t partitionOffset,
              std::uint64_t partitionBytes,
              std::vector<RootEntry> *entries,
              std::wstring *error = nullptr);
bool streamRootFile(const image::CardSource &imagePath,
                    std::uint64_t partitionOffset,
                    std::uint64_t partitionBytes, std::wstring_view name,
                    void *outputHandle, std::uint64_t *bytes,
                    std::wstring *error = nullptr);
// Receives a file's bytes in order; returning false stops the read.
using ByteSink = std::function<bool(const std::uint8_t *data, std::size_t bytes)>;
bool streamRootFile(const image::CardSource &imagePath,
                    std::uint64_t partitionOffset,
                    std::uint64_t partitionBytes, std::wstring_view name,
                    const ByteSink &sink, std::uint64_t *bytes,
                    std::wstring *error = nullptr);
bool extract(const std::wstring &imagePath, std::uint64_t partitionOffset,
             std::uint64_t partitionBytes, const std::wstring &destination,
             ExtractStats *stats, std::wstring *error = nullptr,
             const ExtractProgress &progress = {});

}  // namespace kiki::native::fat
