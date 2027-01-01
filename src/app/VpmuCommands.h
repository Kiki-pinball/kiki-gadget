#pragma once

#include <string>

namespace kiki::gadget_app {
struct AppState;
void importTableOrGame(AppState *state, const std::wstring &source);
void showVpmuSetup(AppState *state);
std::wstring vpmuPlayer(AppState *state);
std::wstring vpmuSettings(const std::wstring &player);
}
