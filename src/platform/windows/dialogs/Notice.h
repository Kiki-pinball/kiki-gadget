#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

// Kiki alerts retain Win32 button IDs and default-button semantics.
// Unsupported flags, cross-thread owners and high contrast use the OS dialog.
namespace kiki::native::notice {

int show(HWND owner, const wchar_t *text, const wchar_t *title, UINT flags);

}  // namespace kiki::native::notice
