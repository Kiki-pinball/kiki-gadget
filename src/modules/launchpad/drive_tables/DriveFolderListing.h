#pragma once

#include "modules/download_accounts/GoogleDriveEntry.h"
#include <cstdint>
#include <future>
#include <string>
#include <string_view>
#include <vector>

/* HWND-free interpretation of the Kiki project's Google Drive listings:
 * which files in a game folder are tables and which are their companions,
 * and how well a folder name matches the selected game. The Drive is read
 * live through the Shared Library file service, so a table added to the
 * shared folder shows up without a catalog rebuild. parseFolderPage is the old
 * public-page scrape; the Drive left link-sharing on 2026-09-11, so no
 * production path fetches such a page anymore and only its tests call it.
 * Everything here is testable without a window or a network. */
namespace kiki::native::drive_tables {

/* The root folder of the Shared Library Drive, empty unless the build
 * configures one; its children are one folder per game plus
 * "_"-prefixed folders for other project material. */
#ifndef KIKI_ROOT_ID
#define KIKI_ROOT_ID L""
#endif
inline constexpr std::wstring_view kKikiRootFolderId =
    KIKI_ROOT_ID;

using DriveEntry = google_drive::DriveEntry;

/* One entry per data-id / data-tooltip pair of a public folder page. The
 * tooltip is the name plus a kind word ("Binary", "Shared folder"); HTML
 * entities are decoded. Shortcuts are skipped: they point outside the
 * folder and cannot be downloaded through the folder's own listing. */
std::vector<DriveEntry> parseFolderPage(std::string_view html);

/* The browser page of a folder, also what the listing is scraped from. */
std::wstring folderPageUrl(std::wstring_view folderId);

/* A table and the same-stem files that travel with it (.ini, .vbs,
 * .directb2s, .scv). Offers are ordered newest first by a natural comparison of
 * the names, so "v1.10" sorts after "v1.9". */
struct TableOffer {
    DriveEntry table;
    std::vector<DriveEntry> companions;
};

std::vector<TableOffer> tableOffers(const std::vector<DriveEntry> &files);

/* "with .ini, .vbs" or "table only", for the row's second line. */
std::wstring companionSummary(const TableOffer &offer);

/* Game folders are the root's children whose names do not start with "_",
 * sorted alphabetically. */
std::vector<DriveEntry> gameFolders(const std::vector<DriveEntry> &rootEntries);

// One permission-filtered root listing per membership check. Background
// readers can share the pending result. The launchpad only polls it.
struct GameFolderList {
    std::vector<DriveEntry> folders;
    std::wstring error;
};
using SharedGameFolders = std::shared_future<GameFolderList>;

/* The selected game in Stern's terms, as the app knows it. Any field may
 * be empty; the score uses whatever is there. */
struct GameKey {
    std::wstring title;    // "Foo Fighters"
    std::wstring edition;  // "LE", "Pre", "Premium", "Pro" or empty
    int year = 0;
    std::wstring gameId;   // "foo_fighters_le", used when the title is unknown
};

/* How well a Drive folder name fits the game: an exact
 * "<title> <edition> (Stern <year>)" (or without "Stern ") scores highest,
 * then title and edition compared with case, punctuation and diacritics
 * folded ("Beyoncé" against "Beyonce", "&" against "and"), then the title
 * alone; 0 when nothing fits. A matching year adds to any non-zero score. */
int folderMatchScore(const std::wstring &folderName, const GameKey &game);

// Availability must not advertise a Pro ROM for a Premium/LE table.
int tableFolderMatchScore(const std::wstring &folderName, const GameKey &game);

// Only a unique, compatible table folder can be picked automatically.
int bestFolderIndex(const std::vector<DriveEntry> &folders,
                    const GameKey &game);

bool showTableFolder(const SharedGameFolders &listing, const GameKey &game, bool knownSpike);

// Explain an unmatched selection without confusing restricted access with a tie.
std::wstring unmatchedFolderNotice(const std::vector<DriveEntry> &folders,
                                  const GameKey &game);

/* "12.3 MB", "820 KB", "1.2 GB". */
std::wstring sizeText(std::uint64_t bytes);

/* Case-insensitive name comparison, used to find installed copies. */
bool sameName(std::wstring_view left, std::wstring_view right);

}  // namespace kiki::native::drive_tables
