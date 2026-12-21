#include "RuntimeStartupStatus.h"

using namespace kiki::native::startup;

constexpr kiki_runtime_startup_status_t initializing() {
    kiki_runtime_startup_status_t s{};
    s.struct_size = sizeof(s);
    s.status_version = KIKI_STARTUP_STATUS_VERSION;
    s.runtime_instance_id = s.session_generation = s.reinitialization_generation = 1;
    s.status = KIKI_STARTUP_INITIALIZING;
    s.required_roots = 2;
    return s;
}

constexpr bool competingReaders() {
    StartupWindow window;
    auto s = initializing();
    if (window.update(KIKI_HOST_BUSY, {}, 0) != Banner::Hidden) return false;
    for (uint64_t ms = 50; ms <= 3000; ms += 50) {
        const auto banner = ms % 200 == 50 ? window.update(KIKI_HOST_OK, s, ms)
                                          : window.update(KIKI_HOST_BUSY, {}, ms);
        if (banner != Banner::Initializing) return false;
    }
    s.status = KIKI_STARTUP_COMPLETE;
    s.entered_roots = s.completed_roots = s.required_roots;
    return window.update(KIKI_HOST_OK, s, 3050) == Banner::Hidden &&
           window.update(KIKI_HOST_BUSY, {}, 3100) == Banner::Hidden;
}

constexpr bool boundedWait() {
    StartupWindow window;
    auto s = initializing();
    window.update(KIKI_HOST_OK, s, 100);
    if (window.update(KIKI_HOST_BUSY, {}, 1100) != Banner::Initializing ||
        window.update(KIKI_HOST_BUSY, {}, 1101) != Banner::Unknown ||
        window.update(KIKI_HOST_OK, s, 1200) != Banner::Initializing ||
        window.update(KIKI_HOST_OK, s, 90100) != Banner::Unknown) return false;
    ++s.reinitialization_generation;
    if (window.update(KIKI_HOST_OK, s, 90200) != Banner::Initializing) return false;
    ++s.session_generation;
    return window.update(KIKI_HOST_OK, s, 190000) == Banner::Initializing;
}

constexpr bool invalidSamples() {
    StartupWindow window;
    auto s = initializing();
    window.update(KIKI_HOST_OK, s, 100);
    if (window.update(KIKI_HOST_WRONG_STATE, {}, 150) != Banner::Unknown) return false;
    window.update(KIKI_HOST_OK, s, 200);
    s.completed_roots = 1; // More completed than entered.
    if (window.update(KIKI_HOST_OK, s, 250) != Banner::Unknown ||
        window.update(KIKI_HOST_BUSY, {}, 300) != Banner::Unknown) return false;
    s.status = KIKI_STARTUP_UNAVAILABLE;
    return window.update(KIKI_HOST_OK, s, 350) == Banner::Hidden;
}

static_assert(competingReaders());
static_assert(boundedWait());
static_assert(invalidSamples());
static_assert(current(Banner::Initializing, 101, 100) == Banner::Initializing);
static_assert(current(Banner::Initializing, 100, 1101) == Banner::Unknown);

int main() {}
