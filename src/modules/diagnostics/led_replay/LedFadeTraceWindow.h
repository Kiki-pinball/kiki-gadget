#pragma once
#include <windows.h>
#include <string>
namespace kiki::native::led_replay {
HWND showFadeTrace(HWND owner, const std::wstring &suggestedFile = {});
}
