#pragma once

#include <mutex>

namespace kiki::gadget_app {

// Startup history preparation and selected-game preparation may request the
// same save. Central installations acquire this only from workers. Legacy
// portable identity migration retains its original synchronous UI lane.
inline std::mutex &gamePreparationMutex() {
    static std::mutex mutex;
    return mutex;
}

} // namespace kiki::gadget_app
