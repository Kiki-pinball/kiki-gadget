#pragma once
#include "modules/launchpad/vps_feedback/VpsFeedback.h"

namespace kiki::gadget_app {
struct AppState;
namespace vps_ui {
struct Plays {
    native::vps_feedback::Session session;
    std::vector<native::vps_feedback::Release> pending;
};
void completePlay(AppState &state);
void offerReminders(AppState &state);
} // namespace vps_ui
} // namespace kiki::gadget_app
