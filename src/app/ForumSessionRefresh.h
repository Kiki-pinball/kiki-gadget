#pragma once

#include <cstdint>
#include <string>

namespace kiki::gadget_app {
struct AppState;

/* Saved forum sign-ins age out server-side; the one Gadget kept from
 * 2026-09-09 was a guest by 2026-09-18 although a browser sign-in in
 * between did not retire it. Touching each site with its cookies keeps the
 * session current and surfaces a dead one early instead of at download
 * time. Once after startup, then every twelve hours while Gadget runs. */
inline constexpr std::uint64_t kForumRefreshIntervalMs = 12ULL * 60 * 60 * 1000;

/* Pure scheduling: due once startup finished and no refresh ran yet, then
 * whenever the interval has passed, never while another refresh runs or the
 * app is busy with a modal dialog or a forum window (which own the saved
 * session files while they sign in or download). */
inline bool forumRefreshDue(std::uint64_t nowMs, std::uint64_t lastStartedMs,
                            bool startupFinished, bool running, bool busy) {
    if (!startupFinished || running || busy) return false;
    return lastStartedMs == 0 || nowMs - lastStartedMs >= kForumRefreshIntervalMs;
}

/* Poll-timer hook: starts the refresh worker when due. */
void serviceForumSessionRefresh(AppState *state);
/* Main-thread completion: joins the worker and reports stale sign-ins on
 * the status line. `stale` is the heap string the worker posted. */
void finishForumSessionRefresh(AppState *state, std::wstring *stale);
} // namespace kiki::gadget_app
