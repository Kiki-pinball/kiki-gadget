#pragma once

#include "Palette.h"

namespace kiki::native::tool_theme {

// A complementary accent for the one action that should stand apart from ordinary primaries.
ButtonColors featuredActionButton(std::wstring_view palette, bool pressed, bool highContrast);

} // namespace kiki::native::tool_theme
