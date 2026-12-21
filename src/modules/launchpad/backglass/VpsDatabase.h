#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

/* The Virtual Pinball Spreadsheet's public database, reduced to what the
 * Backglass tool needs: which directB2S and topper files exist for a game
 * and where their download pages live. Parsing and matching are pure so
 * they can be tested on a synthetic document; only loadDatabase touches the
 * network and the cache. */
namespace kiki::native::backglass {

inline constexpr wchar_t kVpsSpreadsheetUrl[] =
    L"https://virtualpinballspreadsheet.github.io/";
inline constexpr wchar_t kVpsDatabaseUrl[] =
    L"https://virtualpinballspreadsheet.github.io/vps-db/db/vpsdb.json";

/* What hostLabel() calls a vpuniverse.com page: the one host whose
 * downloads the Backglass tool can fetch itself. */
inline constexpr wchar_t kVpUniverseLabel[] = L"VPUniverse";

struct BackglassOption {
    std::wstring gameName;
    std::wstring gameId;
    std::wstring manufacturer;
    int gameYear = 0;
    std::wstring fileId;
    std::wstring version;
    std::vector<std::wstring> authors;
    std::vector<std::wstring> features;
    std::wstring comment;
    std::wstring pageUrl;       // the download page, on whichever site hosts it
    std::wstring thumbnailUrl;  // preview image, usually a webp
    std::uint64_t updatedAtMs = 0;
    std::wstring alternatePage{};  // public creator page for a directly hosted media file
    std::vector<std::wstring> parentAuthors{}; // VPX base-table credits for permission requests
};

struct VpsGame {
    std::wstring id;
    std::wstring name;
    std::wstring manufacturer;
    int year = 0;
    std::wstring imageUrl;
    std::vector<BackglassOption> backglasses;
    /* topperFiles rows share the b2sFiles shape, so toppers reuse
     * BackglassOption rather than a parallel struct. */
    std::vector<BackglassOption> toppers;
    std::vector<BackglassOption> roms;
    std::vector<BackglassOption> tables; // VPX releases, including separate mirrors
};

struct Database {
    std::vector<VpsGame> games;
};

/* Parses the whole vpsdb.json document. Games without any supported media
 * or VPX release are dropped, and
 * within one game's column the rows sharing a download page collapse to
 * the newest entry. */
bool parseDatabase(std::string_view json, Database *database,
                   std::wstring *error);

// Exact required ROM set, across both supported forum mirrors. A different
// revision of the same game's ROM is never substituted.
std::vector<BackglassOption> romsFor(const Database &database, std::wstring_view romName);

/* The PinMAME set a romFiles row names: its version column without a
 * trailing ".zip" or surrounding whitespace ("ts_lx5" from " ts_lx5.zip "). */
std::wstring romSetName(std::wstring_view version);

/* Keyword search across romFiles rows, for a set the sheet files under
 * another game or spelling. Every keyword must appear in the game name,
 * the set name, manufacturer, year, comment or an author; game and set
 * hits rank first, one row per download page, capped like
 * searchBackglasses. */
std::vector<BackglassOption> searchRoms(const Database &database,
                                        std::wstring_view keywords);

/* Candidates for one Stern release, best first: a game whose name contains
 * the title, or any backglass whose comment mentions it, ranked by Stern
 * manufacturer, matching year, name match, edition mention, then newest. */
std::vector<BackglassOption> backglassesFor(const Database &database,
                                            std::wstring_view sternTitle,
                                            std::wstring_view edition,
                                            int year);

/* At most this many rows come back from a keyword search; a one-word
 * query such as "star" would otherwise list a good part of the sheet. */
inline constexpr std::size_t kSearchResultLimit = 60;

/* Keyword search across the whole spreadsheet. Every whitespace-separated
 * keyword must appear, after foldedForMatch, in the game name,
 * manufacturer, year, comment or an author of an entry. Best first: most
 * keywords hitting the game name, then Stern manufacturer, then newest.
 * Blank keywords yield nothing. */
std::vector<BackglassOption> searchBackglasses(const Database &database,
                                               std::wstring_view keywords);

/* Topper candidates for one Stern release, ranked exactly like
 * backglassesFor. */
std::vector<BackglassOption> toppersFor(const Database &database,
                                        std::wstring_view sternTitle,
                                        std::wstring_view edition,
                                        int year);

/* Keyword search across topper rows with searchBackglasses' rules and
 * result cap. */
std::vector<BackglassOption> searchToppers(const Database &database,
                                           std::wstring_view keywords);

/* The part of a title worth searching for when the sheet has no entry
 * under the full name: "King Kong" from "King Kong: Myth of Terror
 * Island". A colon or a dash set off by whitespace ends the seed; a hyphen
 * inside a word ("X-Men") is part of the name and stays. */
std::wstring searchSeed(std::wstring_view gameTitle);

/* The site hosting a download page as the user knows it: "VPUniverse",
 * "VPForums", or otherwise the bare domain without "www.". Empty when the
 * URL carries no host. */
std::wstring hostLabel(std::wstring_view pageUrl);

/* Whether the page is on vpuniverse.com, the one host with a signed-in
 * download flow the tool can drive. */
bool onVpUniverse(std::wstring_view pageUrl);

/* Text folded for matching: lower case, punctuation as spaces, single
 * spaces. Exposed so the ranking rule can be tested directly. */
std::wstring foldedForMatch(std::wstring_view text);

/* "YYYY-MM-DD" for a Unix millisecond timestamp, or empty for zero. */
std::wstring isoDate(std::uint64_t unixMs);

/* Today's local date as "YYYY-MM-DD", to compare with LoadReport::cachedOn. */
std::wstring todayIsoDate();

/* Where the cached document lives under the central data root. */
std::wstring cachedDatabasePath();

using LoadProgress = std::function<bool(std::uint64_t downloadedBytes)>;

struct LoadReport {
    bool fromCache = false;  // the cached copy served the request
    bool stale = false;      // the latest fetch failed; using the saved copy
    std::wstring fetchError; // why the fetch failed when it did
    std::wstring cachedOn;   // local "YYYY-MM-DD" the cache file in use was written
};

/* Fetches the latest database on each request. A validated download replaces
 * the cache; offline or invalid responses fall back to the previous copy.
 * Returns false only when neither source produced a usable document. */
bool loadDatabase(Database *database, LoadReport *report, std::wstring *error,
                  const LoadProgress &progress = {});

}  // namespace kiki::native::backglass
