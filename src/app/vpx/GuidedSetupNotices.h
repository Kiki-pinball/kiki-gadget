#pragma once

#include "platform/windows/dialogs/SetupNotice.h"

namespace kiki::gadget_app::guided_setup {

using native::ui_style::setup::Mark;
using native::notice::SetupNotice;

inline constexpr SetupNotice folderProblem{Mark::Warning,
    L"Review the folder path before continuing.", L"OK"};
inline constexpr SetupNotice overwrite{Mark::Warning,
    L"Matching files will be replaced without a backup.", L"&Replace files"};
inline constexpr SetupNotice upgrade{Mark::Warning,
    L"Review the version and location before upgrading.", L"&Upgrade VPX"};
inline constexpr SetupNotice support{Mark::Support,
    L"Review what Kiki will install in your VPX folder.", L"&Install support"};
inline constexpr SetupNotice complete{Mark::Complete,
    L"Visual Pinball and Kiki support are ready.", L"&Done"};
inline constexpr SetupNotice attention{Mark::Warning,
    L"Check the details below before trying again.", L"OK"};

// These flows also run outside Guided Setup, where they keep the ordinary
// notice. The calling code still specifies every original flag and result.
inline int prompt(bool guided, HWND owner, const wchar_t *message, const wchar_t *title,
                  UINT flags, const SetupNotice &presentation) {
    return guided ? native::notice::showSetup(owner, message, title, flags, presentation)
                  : native::notice::show(owner, message, title, flags);
}

} // namespace kiki::gadget_app::guided_setup
