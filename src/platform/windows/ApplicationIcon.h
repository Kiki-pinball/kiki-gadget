#pragma once

#include <windows.h>

namespace kiki::native {

// LoadIcon returns a shared handle owned by Windows.
inline HICON applicationIcon(HINSTANCE instance) {
    return LoadIconW(instance, MAKEINTRESOURCEW(101));
}

} // namespace kiki::native
