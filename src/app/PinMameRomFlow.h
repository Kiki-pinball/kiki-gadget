#pragma once

namespace kiki::gadget_app {
struct AppState;
/* Opens the Backglass tool in ROM mode for the selected ordinary VPX table:
 * the spreadsheet's listings of the PinMAME set its script requires,
 * downloaded through the saved forum sign-ins (or opened in the browser)
 * and installed beside the table. */
void findSelectedPinMameRom(AppState *state);
/* The launchpad's ROM button: Kiki tables run or set up their ROM, ordinary
 * tables find theirs, and a found or unneeded ROM disables it. */
void refreshRomAction(AppState *state);
} // namespace kiki::gadget_app
