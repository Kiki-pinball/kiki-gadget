#pragma once
#include "SystemDefinitions.h"
#include "core/SignedUpdateContract.h"
#include <fstream>

namespace kiki::native::systems {
// Read only the selected plugin's installed inventories. Grants are required
// to acquire a package, never to read its local launch definitions.
inline void loadDefinitions(const std::filesystem::path &vpx, bool refresh = false) {
}
}
