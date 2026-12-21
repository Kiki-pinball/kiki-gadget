#include "KikiGadgetOperations.h"
#include "ForumSessionRefresh.h"
#include "modules/launchpad/backglass/BackglassWindow.h"
#include "modules/launchpad/backglass/ForumSession.h"

namespace kiki::gadget_app {
namespace forum = kiki::native::forum;

void serviceForumSessionRefresh(AppState *state) {
    if (!state || !state->window) return;
    /* A modal dialog (the accounts window signs in there) or an open
     * Backglass/Topper/ROM window may be writing the session files. */
    const bool busy = !IsWindowEnabled(state->window) ||
                      kiki::native::backglass::backglassWindowVisible();
    if (!forumRefreshDue(GetTickCount64(), state->forumRefreshAt, !state->startupLoading,
                         state->forumRefreshRunning.load(), busy))
        return;
    if (state->forumRefreshWorker.joinable()) state->forumRefreshWorker.join();
    state->forumRefreshAt = GetTickCount64();
    state->forumRefreshRunning.store(true);
    const HWND window = state->window;
    const std::wstring dataRoot = state->paths.dataRoot;
    kiki::native::SessionLog *log = &state->log;
    state->forumRefreshWorker = std::thread([window, dataRoot, log] {
        auto stale = std::make_unique<std::wstring>();
        for (const auto provider : {forum::Provider::VPUniverse, forum::Provider::VPForums}) {
            forum::Session session(dataRoot, provider);
            session.load();
            if (!session.signedIn()) continue;
            std::wstring error;
            if (!session.refresh(&error, [log](const std::wstring &line) { log->write(line); }) &&
                !session.signedIn()) {
                if (!stale->empty()) *stale += L" ";
                *stale += error;
            }
        }
        if (PostMessageW(window, kForumSessionsRefreshedMessage, 0,
                         reinterpret_cast<LPARAM>(stale.get())))
            stale.release();
    });
}

void finishForumSessionRefresh(AppState *state, std::wstring *stale) {
    std::unique_ptr<std::wstring> text(stale);
    if (!state) return;
    if (state->forumRefreshWorker.joinable()) state->forumRefreshWorker.join();
    state->forumRefreshRunning.store(false);
    if (text && !text->empty()) appendStatus(state, *text);
}
} // namespace kiki::gadget_app
