#pragma once
#include <string>
#include <vector>

namespace kiki::native::application_launch {
std::wstring quoteArgument(const std::wstring &argument);
bool launch(const std::wstring &executable, const std::vector<std::wstring> &arguments, std::wstring *error);
/* Starts the executable through the UAC prompt (the "runas" verb). A
 * declined prompt returns false with an empty error so the caller can fall
 * back to a plain launch; any other failure sets the error. */
bool launchElevated(const std::wstring &executable, std::wstring *error);
}  // namespace kiki::native::application_launch
