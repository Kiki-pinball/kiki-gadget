#include "VpsFeedbackDialog.h"
#include <algorithm>

namespace kiki::gadget_app::vps_ui {
namespace {
constexpr Bounds artwork{38, 120, 82, 80};
constexpr auto leading = DWRITE_TEXT_ALIGNMENT_LEADING;
constexpr auto trailing = DWRITE_TEXT_ALIGNMENT_TRAILING;
constexpr auto center = DWRITE_TEXT_ALIGNMENT_CENTER;
}

void FeedbackDialog::arrange() {
    const auto *e = entry();
    const bool summary = screen == Screen::Summary, installed = screen == Screen::Installed;
    if (!summary || library.entries.empty()) ShowWindow(control(List), SW_HIDE);
    if (screen != Screen::Drafting) ShowWindow(control(Edit), SW_HIDE);
    if (summary) {
        if (!library.entries.empty()) {
            placeList(List, {26, 124, 508, 350}, 70);
            button(ViewItem, L"View feedback", {356, 490, 180, 42}, Look::Primary, Icon::Heart);
            if (library.dueCount()) button(SnoozeAll, L"Snooze all due for 3 plays", {24, 490, 260, 42}, Look::Snooze, Icon::Moon);
        } else button(Dismiss, L"Close", {410, 490, 126, 42}, Look::Primary);
        return;
    }
    const auto &r = *selected;
    if (screen == Screen::Drafting) {
        scaleInput(Edit);
        showControl(Edit, {26, 146, 508, 205});
        button(Back, L"Back", {24, 486, 106, 42}, Look::Normal, Icon::Back);
        button(Copy, L"Copy & open comments", {256, 486, 280, 42}, Look::Primary, Icon::Copy, Icon::Open,
               text(Edit).find_first_not_of(L" \t\r\n") != std::wstring::npos);
        return;
    }
    const bool table = r.kind == feedback::Kind::Table;
    button(People, r.credit(), {136, 169, table ? 252 : 384, 28}, Look::Link);
    if (table) button(Permissions, L"Permissions", {408, 169, 110, 28}, Look::Link);
    if (r.page.url.empty()) {
        button(Original, L"Virtual Pinball Spreadsheet", {24, 292, 284, 42}, Look::Outline, Icon::None, Icon::Open);
    } else {
        if (r.page.hasTabs()) {
            button(Rate, std::wstring(L"Rate ") + feedback::noun(r.kind), {24, 276, 204, 42}, Look::Outline, Icon::Star, Icon::Open);
            button(Comment, L"Leave a comment", {240, 276, 296, 42}, Look::Primary, Icon::Comment, Icon::Open);
        } else {
            button(Comment, L"Rate or comment on " + r.page.site, {24, 276, 512, 42}, Look::Primary, Icon::Star, Icon::Open);
        }
        button(Draft, draft().empty() ? L"Draft a comment here" : L"Continue your draft",
               {24, 326, 310, 30}, Look::Link, Icon::Pencil);
        button(Reports, L"Read existing reports on " + r.page.site, {116, 365, 406, 28}, Look::Link, Icon::None, Icon::Open);
    }
    if (installed || !e || r.page.url.empty()) {
        if (installed && e && !r.page.url.empty() && e->mode != Mode::Done)
            button(Done, L"I’ve rated or commented", {24, 441, 280, 42}, Look::Outline, Icon::Check);
        button(Dismiss, L"Close", {402, 441, 134, 42}, Look::Primary);
    } else if (e->mode == Mode::Done) {
        button(Done, L"Undo feedback confirmation", {24, 441, 302, 42}, Look::Outline, Icon::Back);
        button(Dismiss, L"Done", {402, 441, 134, 42}, Look::Primary);
    } else {
        if (e->active()) button(Later, L"Snooze for 3 plays", {24, 441, 216, 42}, Look::Snooze, Icon::Moon);
        button(Done, L"I’ve rated or commented", {252, 441, 284, 42}, Look::Outline, Icon::Check);
        if (!e->attached.empty())
            button(Disable, e->mode == Mode::Off ? L"Turn reminders back on" :
                   std::wstring(L"Don’t remind me again for this ") + feedback::noun(r.kind),
                   {250, 498, 286, 32}, Look::Link);
    }
    button(Overview, L"All reminders", {24, 498, 155, 32}, Look::Link, Icon::Back);
}

void FeedbackDialog::row(Surface2D &s, const DRAWITEMSTRUCT &item, float y, float w, float h) {
    if (item.itemID >= library.entries.size()) return;
    const auto &e = library.entries[item.itemID];
    const auto &r = e.release;
    const auto ink = e.due() ? colors.snooze : e.mode == Mode::Done ? colors.green : colors.muted;
    symbol(s, e.mode == Mode::Done ? Icon::Check : e.mode == Mode::Snoozed ? Icon::Moon : Icon::Bell,
           23, y+h/2, ink, (item.itemState & ODS_SELECTED) ? colors.selected : colors.well);
    s.text(45, y+22, r.title, 17, colors.text, true, leading, w-210, 14);
    s.text(w-14, y+22, e.status(), 13, ink, true, trailing, 157, 12);
    s.text(45, y+47, joined({r.description(), r.credit()}), 14, colors.muted, false, leading, w-60, 13);
}

void FeedbackDialog::photos(HDC dc) {
    if (screen != Screen::Detail && screen != Screen::Installed) return;
    if (selected && !selected->thumbnail.empty()) images.draw(dc, pixels(artwork), selected->thumbnail);
}

void FeedbackDialog::draw(Surface2D &s) {
    const auto &c = colors;
    if (screen == Screen::Summary) {
        symbol(s, Icon::Bell, 34, 35, c.snooze, c.top);
        s.text(56, 34, title, 26, c.text, true);
        s.text(24, 71, L"After every third play, Gadget can remind you to thank the creators.", 15, c.muted, false, leading, 512, 14);
        s.text(24, 94, L"Choose a download to leave feedback or change its reminder.", 15, c.muted);
        s.box(24, 122, 512, 354, c.well, 8, c.line);
        if (library.entries.empty()) {
            symbol(s, Icon::Heart, 280, 248, c.accent, c.well);
            s.text(280, 286, readable ? L"No downloads yet" : L"Couldn’t read feedback reminders",
                   19, c.text, true, center, 470);
            s.text(280, 322, readable ? L"Your VPS downloads will appear here." : L"Your saved data has been left unchanged.",
                   15, c.muted, false, center, 470);
        }
        return;
    }
    const auto &r = *selected;
    const auto *e = entry();
    if (screen == Screen::Drafting) {
        s.text(24, 34, L"Draft a comment", 26, c.text, true);
        s.text(24, 72, joined({r.title, r.creator(), r.page.site}), 15, c.muted, false, leading, 512);
        s.text(24, 118, std::wstring(L"What did you enjoy about this ") + feedback::noun(r.kind) + L"?", 17, c.text, true);
        s.box(24, 144, 512, 209, c.well, 7, c.line);
        s.text(24, 378, note.empty() ? L"Gadget copies your draft and opens " + r.page.site + L"." : note,
               15, note.empty() ? c.muted : c.text, false, leading, 512, 13);
        s.text(24, 400, L"Paste and post it there. Your draft stays here until you close this window.", 14, c.muted, false, leading, 512, 13);
        s.text(24, 439, L"Reporting a bug? Read existing reports first. File new issues on the site.", 14, c.muted, false, leading, 512, 13);
        return;
    }
    const bool installed = screen == Screen::Installed, done = e && e->mode == Mode::Done;
    const bool off = e && e->mode == Mode::Off;
    const std::wstring tag = installed ? L"VPX installed" : !e ? L"Thank the creators" :
        e->due() ? L"Feedback reminder  ·  " + std::to_wstring(e->plays) + L" plays" : e->status();
    symbol(s, installed || done ? Icon::Check : e ? Icon::Bell : Icon::Heart, 34, 34,
           installed || done ? c.green : c.snooze, c.top);
    s.text(54, 34, tag, 15, c.muted, true);
    const auto heading = installed ? L"Added to your library" : done ? L"Thanks for leaving feedback" :
        r.kind == feedback::Kind::Table ? L"Enjoying " + r.title + L"?" :
        std::wstring(L"Enjoying this ") + feedback::noun(r.kind) + L"?";
    s.text(24, 76, heading, 26, c.text, true, leading, 512, 20);
    s.box(24, 106, 512, 108, c.well, 10, c.line);
    s.box(38, 120, 82, 80, c.selected, 6);
    if (r.thumbnail.empty()) symbol(s, Icon::Heart, 79, 160, c.accent, c.selected);
    s.text(136, 130, r.title, 18, c.text, true, leading, 378, 15);
    s.text(136, 156, r.description(), 15, c.muted, false, leading, 378);
    if (r.page.url.empty()) {
        s.text(24, 242, L"VPS doesn’t list a community page for this download.", 16, c.text);
        s.text(24, 265, L"Check the creator credits and original listing for ways to say thanks.", 15, c.muted, false, leading, 512, 13);
        s.text(24, 374, L"For bugs, read existing reports on the creator’s website first.", 15, c.muted);
        s.text(24, 396, L"If the issue hasn’t been reported, post it there.", 15, c.muted);
    } else {
        std::wstring line = L"Tell " + r.creator() + (r.authors.size() > 1 ? L" and the team" : L"") + L" what stood out.";
        if (done) line = L"You marked this download as rated or commented on.";
        else if (installed) line = !e ? L"Couldn’t save a reminder for this download." : off ?
            L"Reminders are off for this release." : e->status() + L".";
        s.text(24, 237, line, 16, c.text, false, leading, 512, 14);
        s.text(24, 259, done ? L"Gadget won’t ask again for this release." :
               L"A rating or a short comment on " + r.page.site + L" shows your appreciation.", 15, c.muted, false, leading, 512, 13);
        s.text(24, 379, L"Found a bug?", 14, c.text, true);
        s.text(24, 402, L"If no one has reported it yet, post the issue on the website.", 14, c.muted);
    }
    s.line(24, 424, 536, 424, c.line, 1);
}
} // namespace kiki::gadget_app::vps_ui
