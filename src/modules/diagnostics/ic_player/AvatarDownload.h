#pragma once

#include <windows.h>
#include <functional>

namespace kiki::native::ic_player_window {
// The owner shows the prompt. The completion callback reloads the gallery
// without reloading the player store or replacing an edit in progress.
using AvatarDownload = std::function<void(HWND, std::function<void()>)>;
}
