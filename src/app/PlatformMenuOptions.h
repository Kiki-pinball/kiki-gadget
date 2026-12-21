#pragma once

#include <array>
#include "KikiGadgetConstants.h"
#include "modules/runtime/launch/RomLaunch.h"

namespace kiki::gadget_app {
struct PlatformMenuOption {
    int command;
    kiki::native::rom_launch::RuntimeOption option;
};

inline constexpr std::array<PlatformMenuOption, 0> platformMenuOptions{};

inline const PlatformMenuOption *platformMenuOption(int command) {
    for (const auto &item : platformMenuOptions)
        if (item.command == command) return &item;
    return nullptr;
}
}  // namespace kiki::gadget_app
