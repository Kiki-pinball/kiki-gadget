#pragma once

#include "Notice.h"
#include "../style/SetupSurface.h"

// Opt in to the setup header and descriptive action labels while retaining
// the standard notice's Win32 results, safe default, copy and scrolling.
namespace kiki::native::notice {

struct SetupNotice {
    ui_style::setup::Mark mark;
    const wchar_t *subtitle;
    const wchar_t *action;
};

int showSetup(HWND owner, const wchar_t *text, const wchar_t *title, UINT flags, const SetupNotice &setup);

} // namespace kiki::native::notice
