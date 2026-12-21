#pragma once
#include <windows.h>
#include <string>

namespace kiki::native::desktop_file {
// Ask the existing desktop shell to open a local file with its association.
// The viewer inherits Explorer's environment, not Gadget's runtime/tool paths.
HRESULT open(const std::wstring &path);
bool webAddress(const std::wstring &url);
// Open HTTP(S) in the default browser through Explorer, with a clean environment.
HRESULT openUrl(const std::wstring &url);
}
