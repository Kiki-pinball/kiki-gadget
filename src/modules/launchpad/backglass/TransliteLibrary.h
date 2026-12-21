#pragma once

#include "modules/download_accounts/GoogleDriveEntry.h"

#include <string>
#include <string_view>
#include <vector>

/* The "_Backglass" folder on Kiki's Google Drive, read as a library of
 * translite artwork that the Backglass tool can turn into a .directb2s.
 *
 * Files are named "<family>__<variant>.<ext>". The family is a game's Kiki
 * profile id with its edition token removed, so DEADPOOL_LE and DEADPOOL_PRO
 * share the family "deadpool" and every edition of a game is offered every
 * piece of art for it -- run Premium, install the Pro glass.
 *
 * The double underscore is doing real work. Inferring where the family ends
 * would need an open-ended vocabulary of edition words, and "home", "70th",
 * "blood_red_kiss", "comic_art" and "super_le" are art variants rather
 * than editions. Worse, guessing invites the failure this design exists to
 * prevent: "jurassic_park" must never swallow "jurassic_park_the_pin",
 * which is a different machine. Two different families, and no amount of
 * ranking can confuse them.
 *
 * Everything here is pure: no window, no network. The listing arrives as
 * DriveEntry values from whichever path fetched it. */
namespace kiki::native::backglass {

using DriveEntry = google_drive::DriveEntry;

/* A "_"-prefixed folder, so the Drive Tables window's gameFolders() already
 * excludes it from the per-game folders. */
inline constexpr std::wstring_view kTransliteFolderName = L"_Backglass";

/* The id of "_Backglass" among the Kiki root's children, or empty when it is
 * not there. */
std::wstring transliteFolderId(const std::vector<DriveEntry> &rootEntries);

/* The id of any "_"-prefixed library folder among the Kiki root's children,
 * or empty. The topper library ("_Topper") shares this lookup. */
std::wstring libraryFolderId(const std::vector<DriveEntry> &rootEntries,
                             std::wstring_view folderName);

/* A game id with its trailing edition token removed: "deadpool_pro" ->
 * "deadpool", "beatles_diamond" -> "beatles". Ids that carry no edition
 * ("batman_66", "elvira3") come back unchanged. */
std::wstring familyOf(std::wstring_view gameId);

/* The trailing edition token itself, or empty: "deadpool_pro" -> "pro". */
std::wstring editionOf(std::wstring_view gameId);

struct TransliteOption {
    DriveEntry file;
    std::wstring family;
    std::wstring variant;       // raw, as in the filename: "blood_red_kiss"
    std::wstring variantLabel;  // for the row: "Blood Red Kiss"
    /* The variant is this game's own edition, so it is the closest match and
     * sorts first. Everything else in the family is still installable. */
    bool matchesEdition = false;
    bool kikiTopper = false;
};

/* Every file in the game's family: the edition-matched one first, then the
 * rest by label. Empty when the family has no art yet, and empty for an
 * empty game id: a game Kiki cannot identify owns nothing in the library,
 * so it is never handed another game's art by accident. */
std::vector<TransliteOption> translitesFor(const std::vector<DriveEntry> &files,
                                           std::wstring_view gameId);

/* The whole folder, by family then variant. Backs a "show everything" view so
 * art for games Kiki has no profile for yet is still reachable and
 * installable. */
std::vector<TransliteOption> allTranslites(const std::vector<DriveEntry> &files);

/* The same two listings for any library folder that follows the
 * "<family>__<variant>.<ext>" scheme; `accepted` decides which file names
 * become rows. The topper library ("_Topper") reuses these so the family
 * and edition rules above stay in one place. */
using LibraryFileFilter = bool (*)(std::wstring_view fileName);
std::vector<TransliteOption> libraryOptionsFor(
    const std::vector<DriveEntry> &files, std::wstring_view gameId,
    LibraryFileFilter accepted);
std::vector<TransliteOption> allLibraryOptions(
    const std::vector<DriveEntry> &files, LibraryFileFilter accepted);

/* The rows a typed search finds across the whole folder, so the Kiki rows
 * follow the search the same way the spreadsheet rows do. Every
 * whitespace-separated keyword must appear, folded like the spreadsheet
 * search (foldedForMatch), in the row's "<family> <variant>" text:
 * "jurassic park" finds both Jurassic Park families, "pin" only the home
 * edition, and blank keywords find nothing. Ordered like allLibraryOptions. */
std::vector<TransliteOption> searchLibraryOptions(
    const std::vector<DriveEntry> &files, std::wstring_view keywords,
    LibraryFileFilter accepted);
std::vector<TransliteOption> searchTranslites(const std::vector<DriveEntry> &files,
                                              std::wstring_view keywords);

/* Whether a name ends in an image extension this tool can decode. */
bool isTransliteImage(std::wstring_view fileName);

}  // namespace kiki::native::backglass
