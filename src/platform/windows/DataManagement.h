#pragma once

#include <string>

namespace kiki::native::data_management {

bool isVpxProcessName(const std::wstring &name);
// Treat an incomplete process scan as busy before moving folders or editing display settings.
bool vpxRunning();
bool isDataWriterProcessName(const std::wstring &name);
bool otherDataWriterRunning(std::wstring *error);
bool validateDataDirectory(const std::wstring &target,
                           const std::wstring &expectedRoot,
                           std::wstring *error);
bool clearDataDirectory(const std::wstring &target,
                        const std::wstring &expectedRoot,
                        std::wstring *error);

}  // namespace kiki::native::data_management
