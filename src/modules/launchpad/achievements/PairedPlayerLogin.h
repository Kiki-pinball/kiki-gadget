#pragma once

#include "modules/updates/installation/FrontendMaintenance.h"
#include <kiki_host_catalog.h>
#include <cstdio>
#include <filesystem>

namespace kiki::native::achievements {

// A profile lookup also returns LINKED. Only a new pairing should change
// VPX's default, so a later manual opt-out survives opening Gadget.
inline void enableLoginAfterPairing(uint32_t action, kiki_host_ic_pair_state &reply,
                                    const std::wstring &ini) noexcept {
    if (reply.state != KIKI_IC_LINKED) return;
    if (action != KIKI_IC_CHECK && action != KIKI_IC_ACCEPT
#ifdef KIKI_IC_CONNECT
        && action != KIKI_IC_CONNECT
#endif
    ) return;

    try {
        const std::filesystem::path path(ini);
        if (path.is_absolute()) {
            std::filesystem::create_directories(path.parent_path());
            if (maintenance::setIniValue(ini, L"Plugin.Kiki", L"IcOnline", L"1")) return;
        }
    } catch (...) {
        // The runtime already saved the pairing. Keep it even if VPX is read-only.
    }
    std::snprintf(reply.message, sizeof(reply.message),
                  "Cabinet connected. Could not save VPX settings. Turn on Enable player login "
                  "in Kiki > Players & Login > Login settings.");
}

} // namespace kiki::native::achievements
