#pragma once

#include <windows.h>

namespace kiki::native {

// Shared tool windows run in Full (kiki.rc, 101) and Lite (Lite.rc, 1).
// LoadIcon returns a shared handle owned by Windows.
inline HICON applicationIcon(HINSTANCE instance) {
    if (auto icon = LoadIconW(instance, MAKEINTRESOURCEW(101))) return icon;
    return LoadIconW(instance, MAKEINTRESOURCEW(1));
}

} // namespace kiki::native
