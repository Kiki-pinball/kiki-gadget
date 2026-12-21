#pragma once

#include "../../../core/SignedUpdateContract.h"

#include <string>

namespace kiki::native::update_policy {

inline bool installedBuildMayUpdate(
    const kiki::native::update::Component &component,
    const std::string &installedSha256) {
    // These are complete replacements. Keep the observed hash for the
    // transaction journal so a concurrent edit still aborts activation.
    return (component.id == "kiki-gadget" || component.id == "kiki-runtime" ||
            component.id == "vpx-plugin") && installedSha256.size() == 64 &&
           installedSha256.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos;
}

}  // namespace kiki::native::update_policy
