#include "VpsDatabase.h"

#include "VpsDatabaseDetail.h"

/* The topper queries live beside the backglass ones but in their own
 * translation unit so VpsDatabase.cpp keeps shrinking toward the layout
 * gate instead of growing with every new file column. */
namespace kiki::native::backglass {

std::vector<BackglassOption> toppersFor(const Database &database,
                                        std::wstring_view sternTitle,
                                        std::wstring_view edition,
                                        int year) {
    return detail::rankedForRelease(database, &VpsGame::toppers, sternTitle,
                                    edition, year);
}

std::vector<BackglassOption> searchToppers(const Database &database,
                                           std::wstring_view keywords) {
    return detail::searchColumn(database, &VpsGame::toppers, keywords);
}

int defaultDownloadChoice(const std::vector<std::wstring> &assetNames,
                          const std::wstring &gameTitle) {
    /* Popular topper pages bundle files for dozens of games behind one
     * download; preselecting the best title match saves the user a hunt
     * through the pack. No match keeps the first row. */
    const std::vector<std::wstring> keywords =
        detail::foldedKeywords(gameTitle);
    int best = 1;
    std::size_t bestScore = 0;
    for (std::size_t index = 0; index < assetNames.size(); ++index) {
        const std::wstring folded = foldedForMatch(assetNames[index]);
        std::size_t score = 0;
        for (const std::wstring &word : keywords)
            if (detail::containsWord(folded, word)) score++;
        if (score > bestScore) {
            bestScore = score;
            best = static_cast<int>(index) + 1;
        }
    }
    return best;
}

}  // namespace kiki::native::backglass
