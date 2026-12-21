#pragma once

#include "Notice.h"

namespace kiki::native::notice {

// True only when the user checks the box and explicitly accepts with OK.
bool showOptional(HWND owner, const wchar_t *text, const wchar_t *title, const wchar_t *checkbox);

} // namespace kiki::native::notice
