#pragma once

#include "platform/windows/CustomWindowChrome.h"

namespace kiki::gadget_app {

constexpr wchar_t kProductName[] = L"Kiki";

/* Windows uses the semantic caption style together with this non-empty text
 * when identifying the app in task switching and accessibility surfaces. */
constexpr DWORD kMainWindowStyle =
    native::custom_window_chrome::kResizableWindowStyle;

}  // namespace kiki::gadget_app
