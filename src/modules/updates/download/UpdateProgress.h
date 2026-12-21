#pragma once
#include <algorithm>
#include <cstdint>
#include <functional>
#include <string>

namespace kiki::native::update_progress {
// A snapshot describes just the current operation. A zero total is unknown.
struct Activity {
    std::wstring phase, file;
    std::uint64_t bytes = 0, totalBytes = 0, files = 0, totalFiles = 0;
    bool empty() const { return phase.empty(); }
    double fraction() const {
        if (totalBytes) return double(std::min(bytes,totalBytes))/totalBytes;
        if (totalFiles) return double(std::min(files,totalFiles))/totalFiles;
        return -1.0;
    }
};
using Notify = std::function<void(Activity)>;
}
