#include "VpsBrowser.h"
#include <algorithm>
#include <sstream>

namespace kiki::gadget_app::vps_ui {

std::wstring VpsBrowser::siteFor(const vps::BackglassOption &row) {
    const auto site = vps::hostLabel(row.pageUrl);
    if (site == L"pinballnirvana.com") return L"Pinball Nirvana";
    if (site == L"vpdb.io") return L"VPDB";
    return site.empty() ? L"Other" : site;
}

std::wstring VpsBrowser::subtitle(const vps::VpsGame &g) {
    return joined({g.manufacturer, g.year > 0 ? std::to_wstring(g.year) : L""});
}

const vps::VpsGame *VpsBrowser::game() const {
    return selected >= 0 && static_cast<size_t>(selected) < matches.size()
        ? &database.games[matches[selected].game] : nullptr;
}
const vps::BackglassOption *VpsBrowser::release() const {
    const auto *g = game();
    if (!g || version < 0 || static_cast<size_t>(version) >= matches[selected].releases.size()) return nullptr;
    return &g->tables[matches[selected].releases[version]];
}
const feedback::Entry *VpsBrowser::receipt() const {
    return current ? library.find(*current) : nullptr;
}
bool VpsBrowser::remind() const {
    if (!current || current->page.url.empty()) return false;
    if (const auto *e = receipt()) return e->mode != Mode::Off && e->mode != Mode::Done;
    return !optedOut.count({current->fileId, current->page.url});
}

void VpsBrowser::buildIndex() {
    index.clear();
    std::map<std::wstring, unsigned> counts;
    for (size_t i = 0; i < database.games.size(); ++i) {
        const auto &g = database.games[i];
        if (g.tables.empty()) continue;
        SearchRow row;
        row.game = i;
        row.fields = vps::foldedForMatch(g.name + L" " + subtitle(g));
        for (const auto &r : g.tables) {
            row.sites.push_back(siteFor(r));
            ++counts[row.sites.back()];
            row.releaseFields.push_back(vps::foldedForMatch(joined({r.version, r.comment, joined(r.authors),
                                                     joined(r.features), row.sites.back()})));
        }
        index.push_back(std::move(row));
    }
    sites.clear();
    for (const auto &[site, count] : counts) sites.push_back(site);
    std::stable_sort(sites.begin(), sites.end(), [&](const auto &a, const auto &b) { return counts.at(a) > counts.at(b); });
}

void VpsBrowser::search(bool keep) {
    if (!loaded) return;
    searchAt = 0;
    std::wistringstream query(vps::foldedForMatch(text(Query)));
    std::vector<std::wstring> words;
    for (std::wstring word; query >> word;) words.push_back(std::move(word));
    const auto *previous = keep ? game() : nullptr;
    const auto *oldRelease = keep ? release() : nullptr;
    matches.clear();
    for (const auto &row : index) {
        const auto &g = database.games[row.game];
        Match match{row.game, {}, 0};
        for (size_t i = 0; i < g.tables.size(); ++i) {
            if (!filter.empty() && filter != row.sites[i]) continue;
            if (!std::all_of(words.begin(), words.end(), [&](const auto &word) {
                return row.fields.find(word) != row.fields.npos ||
                       row.releaseFields[i].find(word) != row.releaseFields[i].npos;
            })) continue;
            match.releases.push_back(i);
            match.updated = std::max(match.updated, g.tables[i].updatedAtMs);
        }
        if (match.releases.empty()) continue;
        std::stable_sort(match.releases.begin(), match.releases.end(), [&](auto a, auto b) {
            return g.tables[a].updatedAtMs > g.tables[b].updatedAtMs;
        });
        matches.push_back(std::move(match));
    }
    std::stable_sort(matches.begin(), matches.end(), [&](const auto &a, const auto &b) {
        if (!alphabetical && a.updated != b.updated) return a.updated > b.updated;
        return _wcsicmp(database.games[a.game].name.c_str(), database.games[b.game].name.c_str()) < 0;
    });
    std::vector<std::wstring> labels;
    int pick = 0;
    version = 0;
    for (const auto &match : matches) {
        const auto &g = database.games[match.game];
        if (previous == &g) {
            pick = static_cast<int>(labels.size());
            for (size_t n = 0; n < match.releases.size(); ++n)
                if (oldRelease == &g.tables[match.releases[n]]) version = static_cast<int>(n);
        }
        labels.push_back(joined({g.name, subtitle(g)}));
    }
    fillList(Games, labels, pick);
    selected = selection(Games);
    selectRelease();
}

void VpsBrowser::selectGame() {
    selected = selection(Games);
    version = 0;
    selectRelease();
}
void VpsBrowser::selectRelease() {
    message.clear();
    current.reset();
    if (const auto *r = release()) current = feedback::describe(feedback::Kind::Table, *r);
    layout();
    if (ready) servicePreview();
}

void VpsBrowser::pickSite() {
    std::vector<Option> options{{L"All sites", {}, {}, {}}};
    int currentSite = 0;
    for (const auto &site : sites) {
        if (site == filter) currentSite = static_cast<int>(options.size());
        options.push_back({site, {}, {}, {}});
    }
    const int index = choose(window, palette, L"Filter by site", L"Show releases from one site or browse all sites.",
                             options, currentSite);
    if (index < 0) return;
    filter = index ? sites[index-1] : L"";
    search();
}

void VpsBrowser::pickRelease() {
    const auto *g = game();
    if (!g) return;
    std::vector<Option> options;
    for (auto i : matches[selected].releases) {
        const auto &r = g->tables[i];
        const auto info = feedback::describe(feedback::Kind::Table, r);
        options.push_back({joined({r.version.empty() ? L"VPX" : L"VPX " + r.version, info.credit()}),
                           joined({siteFor(r), joined(r.features)}), r.comment, vps::isoDate(r.updatedAtMs)});
    }
    const int choice = choose(window, palette, L"Choose a VPX release", g->name, options, version);
    if (choice >= 0) { version = choice; selectRelease(); }
}
} // namespace kiki::gadget_app::vps_ui
