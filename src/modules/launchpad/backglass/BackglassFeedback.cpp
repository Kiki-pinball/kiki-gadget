#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "BackglassWindowDetail.h"
#include "platform/windows/dialogs/Notice.h"

namespace kiki::native::backglass {
namespace {
namespace feedback = vps_feedback;
feedback::Kind feedbackKind(MediaKind kind) {
    switch (kind) {
    case MediaKind::Backglass: return feedback::Kind::Backglass;
    case MediaKind::Topper: return feedback::Kind::Topper;
    case MediaKind::Rom: return feedback::Kind::Rom;
    }
    return feedback::Kind::Backglass;
}

feedback::Release contribution(const State &state, const BackglassOption &option) {
    return feedback::describe(feedbackKind(state.context.kind), option);
}
}

void State::loadFeedback() {
    if (context.paths) feedback::read(context.paths->configDirectory, feedbackLibrary);
}

void State::refreshFeedback() const {
    const auto visible = [&](int id) { return GetWindowLongPtrW(GetDlgItem(window, id), GWL_STYLE) & WS_VISIBLE; };
    const auto hadRate = visible(IdFeedbackRate), hadHistory = visible(IdFeedbackAll);
    const auto *row = selectedOption();
    const bool show = !signInVisible && context.showFeedback && context.paths;
    const bool idle = !downloading && !signingIn && !databaseLoading;
    auto update = [&](int id, bool visible, bool enabled, const wchar_t *text) {
        const HWND child = GetDlgItem(window, id);
        tool_chrome::setTextIfChanged(child, text);
        EnableWindow(child, enabled && idle);
        ShowWindow(child, show && visible ? SW_SHOWNA : SW_HIDE);
    };
    const auto r = row ? contribution(*this, *row) : feedback::Release{};
    const auto *entry = row ? feedbackLibrary.find(r) : nullptr;
    const bool site = !r.page.url.empty();
    const bool completed = entry && entry->mode == feedback::Mode::Done;
    const bool linked = !context.tablePath.empty();
    const bool checked = entry ? entry->active() : row && !declinedFeedback.count(row->pageUrl);
    update(IdFeedbackOpen, row, true, site ? L"Thank the creators" : L"Creator credits");
    update(IdFeedbackRate, site && r.page.hasTabs(), true, L"Rate");
    update(IdFeedbackComment, site, true, r.page.hasTabs() ? L"Comment" : L"Rate or comment");
    update(IdFeedbackChoice, site && linked, !completed,
           completed ? L"Feedback left" : entry ? L"Reminders on" : L"Remind after 3 plays");
    SendMessageW(GetDlgItem(window, IdFeedbackChoice), BM_SETCHECK,
                 checked ? BST_CHECKED : BST_UNCHECKED, 0);
    update(IdFeedbackAll, true, true, L"Reminders");
    if (hadRate != visible(IdFeedbackRate) || hadHistory != visible(IdFeedbackAll)) layout();
}

void State::feedbackAction(int id) {
    if (downloading || signingIn || signInVisible || databaseLoading || !context.showFeedback || !context.paths) return;
    // The modeless media window can be closed while the feedback dialog
    // runs its own message loop. Keep the callback alive independently.
    const auto show = context.showFeedback;
    const auto owner = window;
    const auto *option = selectedOption();
    if (id == IdFeedbackAll) show(owner, nullptr);
    else if (option) {
        const auto r = contribution(*this, *option);
        if (id == IdFeedbackOpen) show(owner, &r);
        else if (id == IdFeedbackChoice) {
            const bool on = SendMessageW(GetDlgItem(window, id), BM_GETCHECK, 0, 0) == BST_CHECKED;
            if (on) declinedFeedback.erase(option->pageUrl);
            else declinedFeedback.insert(option->pageUrl);
            if (feedbackLibrary.find(r) && !feedback::change(context.paths->configDirectory, [&](auto &store) {
                return store.choose(r, on ? feedback::Mode::On : feedback::Mode::Off);
            })) setMessage(L"Could not save this feedback preference.");
        } else if (!r.page.url.empty()) {
            openInBrowser(r.page.link(id == IdFeedbackRate ? feedback::Action::Rate : feedback::Action::Comment));
            return;
        }
    }
    if (!IsWindow(owner) || GetWindowLongPtrW(owner, GWLP_USERDATA) != reinterpret_cast<LONG_PTR>(this)) return;
    loadFeedback();
    refreshFeedback();
}

// Snapshot the exact VPS mirror before sign-in and file selection. Neither
// the current row nor the final download URL identifies the contributor.
void State::captureFeedback(const BackglassOption &source) {
    feedbackSource = source;
    feedbackOptIn = !declinedFeedback.count(source.pageUrl);
}

void State::confirmBrowserSource() {
    feedbackSource.reset();
    if (!browserSource) return;
    const auto source = std::move(*browserSource);
    browserSource.reset();
    const auto r = contribution(*this, source);
    const std::wstring question = L"Did you download this file from the release you opened?\r\n\r\n" +
        r.title + L"  ·  " + r.description() + L"\r\n" + r.credit() +
        L"\r\n\r\nChoose Yes to save these credits with the file. Choose No for an unrelated file.";
    if (notice::show(window, question.c_str(), L"Confirm VPS credits",
                     MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES)
        captureFeedback(source);
}

void State::saveFeedback(const std::wstring &installed, const std::wstring &row) {
    if (!feedbackSource || !context.paths || feedbackSource->pageUrl != row) return;
    const auto r = contribution(*this, *feedbackSource);
    feedbackSource.reset();
    if (!feedback::downloaded(context.paths->configDirectory, r, context.tablePath, installed, feedbackOptIn)) {
        notice::show(window, L"The download succeeded, but Gadget couldn’t save its feedback reminder.",
                     L"Feedback reminders", MB_OK | MB_ICONWARNING);
        return;
    }
    loadFeedback();
    refreshFeedback();
}
} // namespace kiki::native::backglass
