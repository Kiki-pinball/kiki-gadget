#include "SternReleaseNames.h"

#include <algorithm>
#include <cwctype>

namespace kiki::native::stern {
namespace {

bool stripSuffix(std::wstring *value, std::wstring_view suffix) {
    if (!value || value->size() <= suffix.size() ||
        value->compare(value->size() - suffix.size(), suffix.size(), suffix) != 0)
        return false;
    value->resize(value->size() - suffix.size());
    *value = trim(*value);
    return true;
}

std::size_t editDistance(std::wstring_view left, std::wstring_view right) {
    std::vector<std::size_t> previous(right.size() + 1);
    std::vector<std::size_t> current(right.size() + 1);
    for (std::size_t index = 0; index <= right.size(); ++index)
        previous[index] = index;
    for (std::size_t row = 1; row <= left.size(); ++row) {
        current[0] = row;
        for (std::size_t column = 1; column <= right.size(); ++column) {
            const std::size_t substitution = previous[column - 1] +
                (left[row - 1] == right[column - 1] ? 0U : 1U);
            current[column] = std::min({previous[column] + 1,
                                        current[column - 1] + 1,
                                        substitution});
        }
        previous.swap(current);
    }
    return previous.back();
}

}  // namespace

std::wstring trim(std::wstring value) {
    while (!value.empty() && std::iswspace(value.front())) value.erase(0, 1);
    while (!value.empty() && std::iswspace(value.back())) value.pop_back();
    return value;
}

std::wstring normalized(std::wstring_view value) {
    std::wstring result;
    bool separator = true;
    for (wchar_t character : value) {
        character = std::towlower(character);
        if (character == L'\u00e9' || character == L'\u00e8' ||
            character == L'\u00ea' || character == L'\u00eb')
            character = L'e';
        if (character == L'\u2019') character = L'\'';
        if (std::iswalnum(character) || character == L'\'') {
            result.push_back(character);
            separator = false;
        } else if (!separator) {
            result.push_back(L' ');
            separator = true;
        }
    }
    result = trim(result);
    if (result.rfind(L"the ", 0) == 0) result.erase(0, 4);
    return result;
}

std::wstring foldedForSearch(std::wstring_view value) {
    std::wstring result;
    result.reserve(value.size());
    for (wchar_t character : value) {
        character = std::towlower(character);
        if (character == L'\u00e9' || character == L'\u00e8' ||
            character == L'\u00ea' || character == L'\u00eb')
            character = L'e';
        result.push_back(character);
    }
    return result;
}

ParsedName parseName(std::wstring_view value) {
    ParsedName parsed;
    parsed.title = normalized(value);
    const size_t lastSpace = parsed.title.find_last_of(L' ');
    const std::wstring last = lastSpace == std::wstring::npos
        ? parsed.title : parsed.title.substr(lastSpace + 1);
    if (last.size() == 4 &&
        std::all_of(last.begin(), last.end(),
                    [](wchar_t character) { return character >= L'0' && character <= L'9'; })) {
        parsed.year = std::stoi(last);
        parsed.title.resize(lastSpace == std::wstring::npos ? 0 : lastSpace);
        parsed.title = trim(parsed.title);
        for (const auto &release : releaseCatalog())
            if (stripSuffix(&parsed.title, L" " + normalized(release.manufacturer))) break;
    }
    // Match longer catalog editions before generic LE/Pre/Pro suffixes:
    // "Master of Puppets LE" and "Luci Pre" are complete edition names.
    static const auto editions = [] {
        std::vector<std::pair<std::wstring, std::wstring>> result{
            {L" limited edition", L"LE"}, {L" premium", L"Pre"},
            {L" prem", L"Pre"}};
        for (const Release &release : releaseCatalog()) {
            if (release.edition.empty()) continue;
            const auto entry = std::make_pair(L" " + normalized(release.edition), release.edition);
            if (std::find(result.begin(), result.end(), entry) == result.end()) result.push_back(entry);
        }
        std::stable_sort(result.begin(), result.end(), [](const auto &a, const auto &b) {
            return a.first.size() > b.first.size();
        });
        return result;
    }();
    for (const auto &[suffix, edition] : editions) {
        if (stripSuffix(&parsed.title, suffix)) {
            parsed.edition = edition;
            break;
        }
    }
    return parsed;
}

std::size_t titleDistance(const ParsedName &detected,
                          const Release &release) {
    std::size_t best = editDistance(detected.title, normalized(release.title));
    for (const std::wstring &alias : release.aliases)
        best = std::min(best, editDistance(detected.title, normalized(alias)));
    return best;
}

bool editionMatches(const ParsedName &detected, const Release &release) {
    return detected.edition.empty() || detected.edition == release.edition;
}

bool exactTitle(const ParsedName &detected, const Release &release) {
    if (detected.title == normalized(release.title)) return true;
    return std::any_of(release.aliases.begin(), release.aliases.end(),
                       [&](const std::wstring &alias) {
                           return detected.title == normalized(alias);
                       });
}

}  // namespace kiki::native::stern
