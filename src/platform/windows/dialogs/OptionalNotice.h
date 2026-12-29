#pragma once

#include "Notice.h"

namespace kiki::native::notice {

// Closing the notice must not be mistaken for accepting an unchecked box.
enum class OptionalChoice { Cancelled, Unchecked, Checked };
OptionalChoice showOptional(HWND owner, const wchar_t *text, const wchar_t *title,
                            const wchar_t *checkbox, const wchar_t *action = L"OK");

} // namespace kiki::native::notice
