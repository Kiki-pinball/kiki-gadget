#include "SternReleaseCatalog.h"
#include "../IndependentGames.h"

#include "SternReleaseNames.h"

#include <algorithm>
#include <limits>
#include <tuple>

namespace kiki::native::stern {
namespace {

struct ProfileIdentity {
    const wchar_t *key;
    const wchar_t *title;
    const wchar_t *edition;
    int year;
};

const std::vector<ProfileIdentity> &profileIdentities() {
    static const std::vector<ProfileIdentity> profiles{
        {L"avengers infinity le", L"Avengers: Infinity Quest", L"LE", 2020},
        {L"beatles diamond", L"The Beatles", L"Diamond", 2018},
        {L"deadpool le", L"Deadpool", L"LE", 2018},
        {L"dungeons and dragons le", L"Dungeons & Dragons: The Tyrant's Eye", L"LE", 2025},
        {L"foo fighters le", L"Foo Fighters", L"LE", 2023},
        {L"godzilla le", L"Godzilla", L"LE", 2021},
        {L"got le", L"Game of Thrones", L"LE", 2015},
        {L"jaws le", L"JAWS", L"LE", 2024},
        {L"john wick le", L"John Wick", L"LE", 2024},
        {L"jurassic park le", L"Jurassic Park", L"LE", 2019},
        {L"king kong le", L"King Kong: Myth of Terror Island", L"LE", 2025},
        {L"kiss le", L"KISS", L"LE", 2015},
        {L"munsters le", L"The Munsters", L"LE", 2019},
        {L"munsters pro", L"The Munsters", L"Pro", 2019},
        {L"star wars elg", L"Star Wars", L"Home Edition", 2019},
        {L"rush le", L"Rush", L"LE", 2022},
        {L"stranger things le", L"Stranger Things", L"LE", 2019},
        {L"wn", L"Whoa Nellie! Big Juicy Melons", L"", 2015},
        {L"wwe le", L"WWE: WrestleMania", L"LE", 2015},
    };
    return profiles;
}

}  // namespace

Match matchRelease(std::wstring_view detectedName) {
    if (const auto *game = game_catalog::findIndependentGame(detectedName)) {
        for (const auto &release : releaseCatalog())
            if (release.title == game->release.title && release.edition == game->release.edition &&
                release.manufacturer == game->release.manufacturer) return {&release, true, 0};
    }
    const std::wstring profileKey = normalized(detectedName);
    // Preserve complete catalog names before interpreting edition suffixes
    // (for example, "Big Buck Hunter Pro" includes Pro in the title).
    for (const Release &release : releaseCatalog()) {
        if (profileKey == normalized(displayName(release)) ||
            profileKey == normalized(folderName(release))) return {&release, true, 0};
    }
    const auto profile = std::find_if(
        profileIdentities().begin(), profileIdentities().end(),
        [&](const ProfileIdentity &entry) { return entry.key == profileKey; });
    if (profile != profileIdentities().end()) {
        const auto release = std::find_if(
            releaseCatalog().begin(), releaseCatalog().end(),
            [&](const Release &candidate) {
                return candidate.title == profile->title &&
                       candidate.edition == profile->edition &&
                       candidate.year == profile->year;
            });
        if (release != releaseCatalog().end()) return {&*release, true, 0};
    }
    const ParsedName detected = parseName(detectedName);
    Match match;
    match.distance = std::numeric_limits<std::size_t>::max();
    std::size_t exactCandidates = 0;
    for (const Release &release : releaseCatalog()) {
        if (detected.year && detected.year != release.year) continue;
        if (exactTitle(detected, release) && editionMatches(detected, release))
            ++exactCandidates;
        if (!editionMatches(detected, release)) continue;
        const std::size_t distance = titleDistance(detected, release);
        if (distance < match.distance) {
            match.release = &release;
            match.distance = distance;
            match.exact = exactTitle(detected, release) &&
                          (!detected.edition.empty() || release.edition.empty());
        }
    }
    match.exact = match.exact && exactCandidates == 1;
    if (!match.release) match.distance = 0;
    return match;
}

std::vector<const Release *> suggestReleases(std::wstring_view detectedName,
                                             std::size_t maximum) {
    const ParsedName detected = parseName(detectedName);
    std::vector<std::tuple<bool, std::size_t, std::wstring, const Release *>>
        ranked;
    ranked.reserve(releaseCatalog().size());
    for (const Release &release : releaseCatalog()) {
        ranked.emplace_back(!editionMatches(detected, release),
                            titleDistance(detected, release),
                            folderName(release), &release);
    }
    std::stable_sort(ranked.begin(), ranked.end(),
                     [](const auto &left, const auto &right) {
                         return std::get<0>(left) != std::get<0>(right)
                             ? std::get<0>(left) < std::get<0>(right)
                             : std::get<1>(left) != std::get<1>(right)
                                   ? std::get<1>(left) < std::get<1>(right)
                                   : std::get<2>(left) < std::get<2>(right);
                     });
    std::vector<const Release *> result;
    for (const auto &candidate : ranked) {
        if (result.size() >= maximum) break;
        result.push_back(std::get<3>(candidate));
    }
    return result;
}

}  // namespace kiki::native::stern
