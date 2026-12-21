#include "KikiGadgetOperations.h"

#include "modules/vpx/authoring/TableGuidanceWindow.h"

namespace kiki::gadget_app {

void showSelectedTableAuthoring(AppState *state) {
    if (!state) return;
    kiki::native::table_authoring::showWindow(state->window, GetModuleHandleW(nullptr),
        {state->paths, state->workbench.launchpadPalette});
}

}  // namespace kiki::gadget_app
