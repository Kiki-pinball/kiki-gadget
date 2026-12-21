#include "VpsFeedbackDialog.h"
#include "TablePermissions.h"
#include "platform/windows/dialogs/Notice.h"
#include <algorithm>

namespace kiki::gadget_app::vps_ui {

FeedbackDialog::FeedbackDialog(const std::filesystem::path &directory, const std::wstring &scheme,
                               const Release *release, bool installed)
    : Panel(directory, scheme, 560, 552) {
    title = L"Feedback reminders";
    if (release) {
        selected = *release;
        screen = installed ? Screen::Installed : Screen::Detail;
    }
}

bool FeedbackDialog::inGroup(const Release &r) const {
    return group.empty() || std::any_of(group.begin(), group.end(), [&](const auto &g) { return r.same(g); });
}

void FeedbackDialog::reload() {
    library.entries.clear();
    readable = feedback::read(config, library);
    auto &entries = library.entries;
    if (!group.empty())
        entries.erase(std::remove_if(entries.begin(), entries.end(), [&](const auto &e) {
            return !inGroup(e.release);
        }), entries.end());
    std::stable_partition(entries.begin(), entries.end(), [](const auto &e) { return e.due(); });
    int index = 0;
    std::vector<std::wstring> labels;
    for (const auto &e : entries) {
        if (selected && selected->same(e.release)) index = static_cast<int>(labels.size());
        labels.push_back(joined({e.release.title, e.release.description(), e.release.credit(), e.status()}));
    }
    fillList(List, labels, index);
}

void FeedbackDialog::setup() {
    addList(List, L"Downloads and feedback reminders");
    auto edit = add(L"EDIT", L"", WS_TABSTOP | ES_MULTILINE | ES_WANTRETURN |
                    ES_AUTOVSCROLL | WS_VSCROLL, Edit);
    SendMessageW(edit, EM_SETLIMITTEXT, 4000, 0);
    ShowWindow(edit, SW_HIDE);
    reload();
    initial = selected ? (screen == Screen::Installed ? Dismiss :
              selected->page.url.empty() ? People : Comment) : library.entries.empty() ? Close : List;
    if (screen == Screen::Drafting) initial = Edit;
}

std::wstring &FeedbackDialog::draft() {
    for (auto &pair : drafts) if (pair.first.same(*selected)) return pair.second;
    return drafts.emplace_back(*selected, std::wstring()).second;
}

void FeedbackDialog::switchTo(Screen next) {
    note.clear();
    if (screen == Screen::Drafting && selected) draft() = text(Edit);
    screen = next;
    if (next == Screen::Summary) reload();
    if (next == Screen::Drafting) SetWindowTextW(control(Edit), draft().c_str());
    layout();
    if (next == Screen::Summary) focus(library.entries.empty() ? Close : List);
    else if (next == Screen::Drafting) focus(Edit);
    else focus(selected->page.url.empty() ? People : Comment);
}

void FeedbackDialog::update(Mode mode, bool all) {
    bool found = false;
    const bool ok = feedback::change(config, [&](auto &store) {
        if (all) {
            for (auto &e : store.entries) if (inGroup(e.release) && e.due()) {
                e.set(mode);
                found = true;
            }
        } else if (selected) found = store.choose(*selected, mode);
        return found;
    });
    if (!ok || !found) {
        native::notice::show(window, ok ? L"This download is no longer in your list. Reopen feedback reminders."
                             : L"Could not save feedback reminders. Your previous choices are unchanged.",
                             title.c_str(), MB_OK | MB_ICONWARNING);
        return;
    }
    reload();
    if (all || mode == Mode::Snoozed || mode == Mode::Off) {
        if (!group.empty() && !library.dueCount()) { DestroyWindow(window); return; }
        switchTo(Screen::Summary);
    } else switchTo(Screen::Detail);
}

void FeedbackDialog::copyAndOpen() {
    const auto body = text(Edit);
    if (!selected || body.find_first_not_of(L" \t\r\n") == body.npos) return;
    if (!copyDraft(window, body)) {
        SendMessageW(control(Edit), EM_SETSEL, 0, -1);
        focus(Edit);
        note = L"Couldn’t copy. Press Ctrl+C or try again.";
    } else {
        draft() = body;
        note = openSite(window, selected->page.link(Action::Comment))
            ? L"Copied. Paste your comment and post it on the site."
            : L"Your draft is on the clipboard. Try opening the site again.";
    }
    redraw();
}

void FeedbackDialog::command(int id, int notification) {
    if (id == Edit && notification == EN_CHANGE && screen == Screen::Drafting) {
        note.clear();
        EnableWindow(control(Copy), text(Edit).find_first_not_of(L" \t\r\n") != std::wstring::npos);
        redraw();
    } else if (id == Dismiss) DestroyWindow(window);
    else if (id == Overview) {
        group.clear();
        switchTo(Screen::Summary);
    } else if (id == SnoozeAll) update(Mode::Snoozed, true);
    else if (id == ViewItem || (id == List && notification == LBN_DBLCLK)) {
        const int index = selection(List);
        if (index < 0 || static_cast<size_t>(index) >= library.entries.size()) return;
        selected = library.entries[index].release;
        switchTo(Screen::Detail);
    } else if (selected) {
        const auto &r = *selected;
        switch (id) {
        case Permissions: showTablePermissions(window, config, palette, r); break;
        case People: credits(window, palette, r); break;
        case Rate: openSite(window, r.page.link(Action::Rate)); break;
        case Comment: openSite(window, r.page.link(Action::Comment)); break;
        case Reports: openSite(window, r.page.url); break;
        case Original: openSite(window, native::backglass::kVpsSpreadsheetUrl); break;
        case Draft: switchTo(Screen::Drafting); break;
        case Copy: copyAndOpen(); break;
        case Back: switchTo(Screen::Detail); break;
        case Later: update(Mode::Snoozed); break;
        case Done: update(entry() && entry()->mode == Mode::Done ? Mode::On : Mode::Done); break;
        case Disable: update(entry() && entry()->mode == Mode::Off ? Mode::On : Mode::Off); break;
        }
    }
}

void showFeedback(HWND owner, const std::filesystem::path &config, const std::wstring &palette, const Release *release) {
    FeedbackDialog(config, palette, release).open(owner);
}
} // namespace kiki::gadget_app::vps_ui
