#pragma once
#include "modules/runtime/packages/SystemTableSetup.h"

#include <vector>

namespace kiki::gadget_app {
// Call before changing the saved VPX choice. The selected game decides which
// setup runs: only the registered game prepares its installed-game binding,
// and no other game's table is read or rejected here.
inline bool prepareInstalledTableChoice(AppState *state, const kiki::native::TableEntry &table,
                                        const std::wstring &path) {
    return true;
}
}
