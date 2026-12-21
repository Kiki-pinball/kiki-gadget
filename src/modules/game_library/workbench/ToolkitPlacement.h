#pragma once

#include "platform/windows/PortableEnvironment.h"

namespace kiki::native::workbench {

// One mode across games. Each mode has its own window rectangle.
bool toolkitCollapsed(const PortablePaths &paths);
bool saveToolkitCollapsed(const PortablePaths &paths, bool collapsed, std::wstring *error);

}  // namespace kiki::native::workbench
