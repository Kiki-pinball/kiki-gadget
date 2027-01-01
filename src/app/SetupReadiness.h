#pragma once

#include <filesystem>
#include <string>

namespace kiki::gadget_app {
enum class SetupReadiness { Checking, NeedsSetup, NeedsRepair, Ready };

// A single selection can authorize adding support only to a missing folder.
// Existing directories, links and inspection failures need the normal review.
inline bool newSupportDestination(const std::filesystem::path &folder) {
    if (!folder.is_absolute()) return false;
    std::error_code error;
    return std::filesystem::symlink_status(folder, error).type() == std::filesystem::file_type::not_found;
}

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
