#pragma once

#include <string>
#include <vector>

namespace kiki::native::rom_launch {

struct RuntimeProfileCatalogEntry {
    std::wstring profileId;
    std::wstring gameVersion;
    std::wstring gameDirectory;
    std::wstring platform{};
};

using ProfileInventory = std::vector<RuntimeProfileCatalogEntry>;

}  // namespace kiki::native::rom_launch
