#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "TablePermissions.h"
#include <windows.h>
#include <algorithm>
#include <cwctype>

namespace kiki::native::table_permissions {

std::wstring displayName(std::wstring_view name) {
    std::wstring clean;
    bool space = false;
    for (wchar_t c : name) {
        if (c <= 32 || c == 0xa0 || std::iswspace(c)) {
            space = !clean.empty();
            continue;
        }
        if (space) clean += L' ';
        space = false;
        clean += c;
    }
    return clean;
}

bool sameName(std::wstring_view a, std::wstring_view b) {
    return !a.empty() && a.size() == b.size() &&
           CompareStringOrdinal(a.data(), static_cast<int>(a.size()),
                                b.data(), static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
}

size_t Checklist::approved() const {
    return std::count_if(people.begin(), people.end(), [](const auto &p) { return p.approved; });
}

bool Checklist::contains(std::wstring_view name) const {
    const auto clean = displayName(name);
    return std::any_of(people.begin(), people.end(), [&](const auto &p) { return sameName(p.name, clean); });
}

bool Checklist::add(std::wstring_view name) {
    auto clean = displayName(name);
    if (clean.empty() || contains(clean)) return false;
    people.push_back({std::move(clean), Credit::Manual, false, {}});
    return true;
}

bool Checklist::remove(size_t index) {
    if (index >= people.size() || people[index].credit != Credit::Manual) return false;
    people.erase(people.begin() + index);
    return true;
}

void Checklist::includeCredits(const Release &release) {
    // Keep earlier credits and manual additions on a catalog refresh. A
    // newly listed author always starts unchecked, regardless of row order.
    const auto include = [&](const std::vector<std::wstring> &names, Credit credit) {
        for (const auto &name : names) {
            auto clean = displayName(name);
            if (clean.empty()) continue;
            const auto it = std::find_if(people.begin(), people.end(),
                [&](const auto &p) { return sameName(p.name, clean); });
            if (it == people.end()) people.push_back({std::move(clean), credit, false, {}});
            else if (it->credit == Credit::Manual || credit == Credit::Table) it->credit = credit;
        }
    };
    include(release.authors, Credit::Table);
    include(release.parentAuthors, Credit::BaseTable);
}

void Checklist::changePlan(const std::wstring &description) {
    if (description == plan) return;
    plan = description;
    for (auto &person : people) person.approved = false;
}

std::wstring draft(const Release &release, const std::wstring &author, const std::wstring &plan) {
    auto title = displayName(release.title);
    const auto version = displayName(release.version);
    if (!version.empty()) title += L" (VPX " + version + L")";
    auto text = L"Hi " + displayName(author) + L",\r\n\r\nThank you for your work on ";
    const auto mentioned = [&](const auto &name) { return sameName(displayName(name), author); };
    if (std::any_of(release.parentAuthors.begin(), release.parentAuthors.end(), mentioned) &&
        std::none_of(release.authors.begin(), release.authors.end(), mentioned))
        text += L"the original table behind ";
    text += title + L". ";
    text += L"I'd like to make a change to this table.";
    if (!plan.empty()) text += L"\r\n\r\n" + plan;
    text += L"\r\n\r\nCould you confirm in writing whether I have your permission to make this change "
            L"and whether I may share the modified table? Please let me know how you'd like to be "
            L"credited, any conditions, and who else I should ask.\r\n\r\nThank you!";
    const auto page = vps_feedback::communityPage(release.page.url);
    if (!page.url.empty()) text += L"\r\n\r\nOriginal release: " + page.url;
    return text;
}

} // namespace kiki::native::table_permissions
