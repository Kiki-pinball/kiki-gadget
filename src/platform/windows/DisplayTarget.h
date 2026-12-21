#pragma once
#include "DisplayControl.h"

namespace kiki::native::display {
inline const Monitor *resolveMonitor(const std::vector<Monitor> &monitors,
                                    const std::wstring &path) {
    if (path.empty())
        return nullptr;
    const Monitor *found = nullptr;
    for (const auto &monitor : monitors) {
        if (monitor.monitorPath != path)
            continue;
        if (found)
            return nullptr; // Ambiguous topology must not select an arbitrary display.
        found = &monitor;
    }
    return found;
}
} // namespace kiki::native::display
