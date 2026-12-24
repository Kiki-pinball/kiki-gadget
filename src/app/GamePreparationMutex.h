#pragma once

#include <mutex>

namespace kiki::gadget_app {

// A storage move and game preparation can target the same save.
inline std::mutex &gamePreparationMutex() {
    static std::mutex mutex;
    return mutex;
}

} // namespace kiki::gadget_app
