#include "VpsBrowser.h"
#include "modules/launchpad/backglass/ForumDownloadPage.h"
#include <algorithm>

namespace kiki::gadget_app::vps_ui {
namespace {
constexpr auto leading = DWRITE_TEXT_ALIGNMENT_LEADING;
constexpr auto center = DWRITE_TEXT_ALIGNMENT_CENTER;
std::wstring countText(size_t count) {
    auto value = std::to_wstring(count);
    for (int i = static_cast<int>(value.size()) - 3; i > 0; i -= 3) value.insert(i, 1, L',');
    return value;
}
}

void VpsBrowser::draw(Surface2D &s) {
    const auto &c = colors;
    s.text(25, 34, title, style::title, c.text, true);
    if (loaded && report.stale) s.text(315, 71, L"Offline copy from " + report.cachedOn, 14, c.snooze);
    const auto due = library.dueCount();
    if (due) {
        s.ellipse(890, 60, 24, 22, c.snooze);
        s.text(902, 71, due > 99 ? L"99+" : std::to_wstring(due), 12, c.well, true, center, 23);
    }
    s.box(25, 157, 890, 481, c.well, 11, c.line);
    s.line(345, 157, 345, 638, c.line, 1);
    s.text(42, 176, L"TABLES", 12, c.muted, true);
    s.text(94, 176, countText(matches.size()), 12, c.muted);
    s.text(284, 176, alphabetical ? L"A–Z" : L"Recent", 12, c.muted, false, DWRITE_TEXT_ALIGNMENT_TRAILING, 66);
    s.line(26, 194, 345, 194, c.line, 1);
    if (!current) {
        symbol(s, Icon::Search, 624, 315, c.accent, c.well);
        s.text(624, 358, loaded ? L"No tables found" : busy ? L"Loading the VPS catalog…" : L"Couldn’t load VPS",
               22, c.text, true, center, 500);
        s.text(624, 394, loaded ? L"Try a shorter search or choose another site." :
               busy ? L"Checking for new tables and releases." : L"Check your connection, then try again.",
               16, c.muted, false, center, 500);
        return;
    }
    const auto &r = *current;
    const auto &g = *game();
    const auto &file = *release();
    s.text(366, 210, g.name, 25, c.text, true, leading, 372, 19);
    s.text(366, 241, subtitle(g), 16, c.muted, false, leading, 372);
    s.text(366, 317, L"VPX RELEASE (" + std::to_wstring(matches[selected].releases.size()) + L")", 12, c.muted, true);
    const auto description = file.features.empty() ? file.comment : joined(file.features);
    s.text(366, 394, description.empty() ? vps::isoDate(file.updatedAtMs) : description, 14, c.muted, false, leading, 372);
    if (native::forum::providerForUrl(file.pageUrl) == native::forum::Provider::None)
        s.text(366, 418, L"Download from the table page, then install the file.", 14, c.snooze, false, leading, 372, 13);
    if (file.thumbnailUrl.empty()) {
        s.box(758, 178, 136, 242, c.selected, 8, c.line);
        s.text(826, 298, L"No preview", 14, c.muted, false, center, 130);
    }
    s.line(346, 440, 915, 440, c.line, 1);
    symbol(s, Icon::Heart, 376, 470, c.accent, c.well);
    s.text(396, 470, L"Thank the creators", 19, c.text, true);
    const auto names = r.creator() + (r.authors.size() > 1 ? L" and the team" : L"");
    s.text(366, 499, L"Tell " + names + L" what you enjoyed about this table.", 15, c.muted, false, leading, 526, 14);
    if (r.page.url.empty()) {
        s.text(366, 543, L"VPS doesn’t list a community page for this release.", 15, c.text);
        s.text(366, 567, L"Check the creator credits and table page for ways to say thanks.", 15, c.muted, false, leading, 526);
        s.text(366, 602, L"Read existing reports first. Post new issues on the creator’s site.", 14, c.muted);
        if (message.empty() && !receipt()) s.text(25, 668, L"Credits will be saved with this download.", 15, c.muted);
    } else {
        s.text(366, 588, L"Found a bug?", 14, c.text, true);
        s.text(366, 610, L"If no one has reported it yet, post the issue on the website.", 14, c.muted);
    }
}

void VpsBrowser::row(Surface2D &s, const DRAWITEMSTRUCT &item, float y, float w, float h) {
    if (item.itemID >= matches.size()) return;
    const auto &match = matches[item.itemID];
    const auto &g = database.games[match.game];
    const auto &c = colors;
    const bool active = item.itemState & ODS_SELECTED;
    s.box(14, y+12, 82, 48, c.group, 6);
    const auto url = artwork(match);
    if (url.empty() || failed.count(url))
        s.text(55, y+h/2, g.name.substr(0, 1), 21, c.accent, true, center, 80);
    s.text(108, y+25, g.name, 17, c.text, true, leading, w-(active ? 140 : 116), 15);
    s.text(108, y+49, subtitle(g), 14, c.muted, false, leading, w-(active ? 140 : 116), 13);
    if (active) symbol(s, Icon::Check, w-16, y+h/2, c.accent, c.selected);
}
} // namespace kiki::gadget_app::vps_ui
