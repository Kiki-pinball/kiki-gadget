#pragma once

#include "VpsDatabase.h"

#include <algorithm>
#include <cstddef>
#include <cwctype>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

/* Ranking and matching shared by the backglass and topper queries, which
 * differ only in the per-game column they walk. Internal to the VpsDatabase
 * translation units; the public surface stays in VpsDatabase.h. */
namespace kiki::native::backglass::detail {
// Injectable transport keeps cache refresh and offline fallback testable.
using DatabaseFetch = std::function<bool(const std::wstring &, std::wstring *)>;
bool loadDatabaseCache(const std::wstring &cachePath, const DatabaseFetch &fetch,
                       Database *database, LoadReport *report, std::wstring *error);


/* The per-game column a query walks: &VpsGame::backglasses or
 * &VpsGame::toppers. */
using FileColumn = std::vector<BackglassOption> VpsGame::*;

inline bool containsWord(const std::wstring &folded, std::wstring_view word) {
    const std::wstring padded = L" " + folded + L" ";
    return padded.find(L" " + std::wstring(word) + L" ") != std::wstring::npos;
}

inline bool mentionsEdition(const std::wstring &foldedText,
                            const std::wstring &foldedEdition) {
    if (foldedEdition.empty()) return false;
    if (containsWord(foldedText, foldedEdition)) return true;
    /* Spreadsheet comments spell the LE out about as often as they
     * abbreviate it. */
    return foldedEdition == L"le" &&
           foldedText.find(L"limited edition") != std::wstring::npos;
}

struct RankedOption {
    int score = 0;
    BackglassOption option;
};

/* Highest score first, newest first within a score, cut to `limit`. */
inline std::vector<BackglassOption> bestFirst(std::vector<RankedOption> ranked,
                                              std::size_t limit) {
    std::stable_sort(ranked.begin(), ranked.end(),
                     [](const RankedOption &left, const RankedOption &right) {
                         if (left.score != right.score)
                             return left.score > right.score;
                         return left.option.updatedAtMs >
                                right.option.updatedAtMs;
                     });
    if (ranked.size() > limit) ranked.resize(limit);
    std::vector<BackglassOption> result;
    result.reserve(ranked.size());
    for (RankedOption &entry : ranked) result.push_back(std::move(entry.option));
    return result;
}

/* The query split on whitespace, each word folded like the fields it is
 * matched against; words that fold to nothing (pure punctuation) drop. */
inline std::vector<std::wstring> foldedKeywords(std::wstring_view keywords) {
    std::vector<std::wstring> terms;
    std::wstring word;
    const auto flush = [&terms, &word]() {
        const std::wstring folded = foldedForMatch(word);
        if (!folded.empty()) terms.push_back(folded);
        word.clear();
    };
    for (wchar_t character : keywords) {
        if (std::iswspace(character)) flush();
        else word.push_back(character);
    }
    flush();
    return terms;
}

inline bool contains(const std::wstring &folded, const std::wstring &term) {
    return folded.find(term) != std::wstring::npos;
}

/* Candidates in `column` for one Stern release, best first: a game whose
 * name contains the title, or any row whose comment mentions it, ranked by
 * Stern manufacturer (+8), matching year (+4), name match (+2), edition
 * mention (+1), then newest. */
inline std::vector<BackglassOption> rankedForRelease(const Database &database,
                                                     FileColumn column,
                                                     std::wstring_view sternTitle,
                                                     std::wstring_view edition,
                                                     int year) {
    std::vector<RankedOption> ranked;
    const std::wstring title = foldedForMatch(sternTitle);
    const std::wstring foldedEdition = foldedForMatch(edition);
    if (title.empty()) return {};
    for (const VpsGame &game : database.games) {
        const bool nameMatch =
            foldedForMatch(game.name).find(title) != std::wstring::npos;
        const bool stern = foldedForMatch(game.manufacturer) == L"stern";
        for (const BackglassOption &option : game.*column) {
            const std::wstring commentFolded = foldedForMatch(option.comment);
            const bool commentMatch =
                commentFolded.find(title) != std::wstring::npos;
            if (!nameMatch && !commentMatch) continue;
            RankedOption candidate;
            candidate.option = option;
            if (stern) candidate.score += 8;
            if (year > 0 && game.year == year) candidate.score += 4;
            if (nameMatch) candidate.score += 2;
            if (mentionsEdition(commentFolded, foldedEdition))
                candidate.score += 1;
            ranked.push_back(std::move(candidate));
        }
    }
    const std::size_t everyCandidate = ranked.size();
    return bestFirst(std::move(ranked), everyCandidate);
}

/* Keyword search across `column` for the whole spreadsheet: every folded
 * keyword must appear in the game name, manufacturer, year, comment or an
 * author. Name hits weigh double so Stern only breaks ties between entries
 * that match the name equally well. Capped at kSearchResultLimit. */
inline std::vector<BackglassOption> searchColumn(const Database &database,
                                                 FileColumn column,
                                                 std::wstring_view keywords) {
    const std::vector<std::wstring> terms = foldedKeywords(keywords);
    if (terms.empty()) return {};
    std::vector<RankedOption> ranked;
    for (const VpsGame &game : database.games) {
        /* The game's own fields fold once per game, not once per file. */
        const std::wstring name = foldedForMatch(game.name);
        const std::wstring manufacturer = foldedForMatch(game.manufacturer);
        const std::wstring year =
            game.year ? std::to_wstring(game.year) : std::wstring();
        const bool stern = manufacturer == L"stern";
        for (const BackglassOption &option : game.*column) {
            std::vector<std::wstring> fileFields{foldedForMatch(option.comment)};
            for (const std::wstring &author : option.authors)
                fileFields.push_back(foldedForMatch(author));
            int nameHits = 0;
            bool everyTermFound = true;
            for (const std::wstring &term : terms) {
                if (contains(name, term)) {
                    ++nameHits;
                    continue;
                }
                const bool elsewhere =
                    contains(manufacturer, term) || contains(year, term) ||
                    std::any_of(fileFields.begin(), fileFields.end(),
                                [&term](const std::wstring &field) {
                                    return contains(field, term);
                                });
                if (!elsewhere) {
                    everyTermFound = false;
                    break;
                }
            }
            if (!everyTermFound) continue;
            RankedOption candidate;
            candidate.option = option;
            candidate.score = nameHits * 2 + (stern ? 1 : 0);
            ranked.push_back(std::move(candidate));
        }
    }
    return bestFirst(std::move(ranked), kSearchResultLimit);
}

}  // namespace kiki::native::backglass::detail
