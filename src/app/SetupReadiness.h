#pragma once

#include <string>

namespace kiki::gadget_app {
enum class SetupReadiness { Checking, NeedsSetup, NeedsRepair, Ready };

// Browsing is a session choice, never evidence of a working runtime.
constexpr bool canOpenLibrary(SetupReadiness state, bool opened) {
    return state == SetupReadiness::Ready || (opened && state != SetupReadiness::Checking);
}

inline constexpr SetupReadiness setupReadiness(bool checking, bool configured, bool ready) {
    if (checking) return SetupReadiness::Checking;
    if (ready) return SetupReadiness::Ready;
    return configured ? SetupReadiness::NeedsRepair : SetupReadiness::NeedsSetup;
}
inline std::wstring setupMessage(SetupReadiness state, const std::wstring &detail = {}) {
    switch (state) {
        case SetupReadiness::Checking: return L"Loading your games and checking your setup...";
        case SetupReadiness::NeedsSetup:
            return L"Choose Guided Setup to install Kiki support, or open the library to add games and manage settings.";
        case SetupReadiness::NeedsRepair:
            return L"Your saved setup needs attention.\n\n" + detail;
        case SetupReadiness::Ready: return {};
    }
    return {};
}
}  // namespace kiki::gadget_app
