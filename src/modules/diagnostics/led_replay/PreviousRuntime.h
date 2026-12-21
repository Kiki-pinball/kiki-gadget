#pragma once

#include <functional>
#include <string>

// Automatic LED Replay snapshots are limited to multi-platform development
// builds. Other builds leave existing files alone and use explicit choices.
namespace kiki::native::previous_runtime {

inline constexpr wchar_t kFolderName[] = L"previous-runtime";

// Returns false when automatic snapshots are disabled or no copy was made.
bool setAside(const std::wstring &dataRoot, const std::wstring &runtimePath,
              const std::function<void(const std::wstring &)> &log);

// Empty if automatic discovery is disabled or the file is missing.
std::wstring previousRuntime(const std::wstring &dataRoot, const std::wstring &runtimeFileName);

}  // namespace kiki::native::previous_runtime
