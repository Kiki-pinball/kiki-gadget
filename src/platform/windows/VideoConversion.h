#pragma once
#include <functional>
#include <string>

namespace kiki::native::video_conversion {
using Progress = std::function<bool(unsigned)>; // false cancels; 0..100 percent

// Creates a silent, non-fragmented H.264 Baseline MP4 using only codecs supplied
// by Windows. Never overwrites an existing output or changes the input. On any
// failure/cancellation the partial output is removed. Run on a worker thread.
bool convert(const std::wstring &input, const std::wstring &output,
             const Progress &progress, std::wstring *error);
} // namespace kiki::native::video_conversion
