#include "SternReleaseCatalog.h"

#include "SternReleaseNames.h"

#include <algorithm>
#include <cwchar>

namespace kiki::native::stern {

std::wstring folderName(const Release &release) {
    return windowsSafeFolderName(displayName(release));
}

std::wstring windowsSafeFolderName(std::wstring_view proposedName) {
    std::wstring result;
    result.reserve(proposedName.size() + 4);
    for (const wchar_t character : proposedName) {
        if (character == L':') {
            if (!result.empty() && result.back() != L' ') result.push_back(L' ');
            result.push_back(L'-');
        } else if (wcschr(L"<>\"/\\|?*", character)) {
            result.push_back(L'-');
        } else {
            result.push_back(character);
        }
    }
    while (!result.empty() &&
           (result.back() == L' ' || result.back() == L'.'))
        result.pop_back();
    return result.empty() ? L"Kiki Table" : result;
}

std::wstring displayName(const Release &release) {
    std::wstring result = release.title;
    std::wstring edition = release.edition;
    // The community writes the model out: "Premium" and "Pro", not the
    // abbreviations Stern's site uses; "LE" stays "LE".
    if (edition == L"Pre") edition = L"Premium";
    if (!edition.empty()) result += L" " + edition;
    // The community names a table folder "Game MODEL (Manufacturer Year)".
    if (release.year > 0)
        result += L" (" + release.manufacturer + L" " + std::to_wstring(release.year) + L")";
    return result;
}

std::wstring displayNameForExactReleaseMatch(std::wstring_view detectedName) {
    const Match match = matchRelease(detectedName);
    return match.exact && match.release ? displayName(*match.release)
                                        : std::wstring();
}

std::vector<ReleaseSearchResult> searchReleases(std::wstring_view query) {
    const std::wstring foldedQuery = foldedForSearch(trim(std::wstring(query)));
    struct RankedRelease {
        ReleaseSearchResult result;
        std::wstring foldedDisplayName;
    };
    std::vector<RankedRelease> ranked;
    ranked.reserve(releaseCatalog().size());
    for (const Release &release : releaseCatalog()) {
        std::wstring foldedDisplayName = foldedForSearch(displayName(release));
        const std::size_t matchStart = foldedQuery.empty()
            ? 0 : foldedDisplayName.find(foldedQuery);
        if (matchStart == std::wstring::npos) {
            const std::wstring key = normalized(query);
            const bool alias = !key.empty() &&
                (normalized(displayName(release)).find(key) != std::wstring::npos ||
                 std::any_of(release.aliases.begin(), release.aliases.end(),
                    [&](const std::wstring &name) {
                        return normalized(name + L" " + release.edition + L" " +
                            std::to_wstring(release.year)).find(key) != std::wstring::npos;
                    }));
            if (!alias) continue;
            ranked.push_back({{&release, 0, 0}, std::move(foldedDisplayName)});
            continue;
        }
        ranked.push_back({{&release, matchStart, foldedQuery.size()},
                          std::move(foldedDisplayName)});
    }
    std::stable_sort(ranked.begin(), ranked.end(),
                     [](const RankedRelease &left,
                        const RankedRelease &right) {
                         if (left.result.matchStart != right.result.matchStart)
                             return left.result.matchStart <
                                    right.result.matchStart;
                         return left.foldedDisplayName <
                                right.foldedDisplayName;
                     });
    std::vector<ReleaseSearchResult> results;
    results.reserve(ranked.size());
    for (RankedRelease &candidate : ranked)
        results.push_back(candidate.result);
    return results;
}

}  // namespace kiki::native::stern
