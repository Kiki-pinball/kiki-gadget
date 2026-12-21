#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "VpsDatabase.h"

#include "VpsDatabaseDetail.h"
#include "ForumDownloadPage.h"
#include "core/Json.h"
#include "modules/launchpad/table_permissions/ParentCredits.h"
#include "modules/updates/download/Download.h"
#include "platform/windows/CentralDataRoot.h"
#include "platform/windows/PortableEnvironment.h"

#include <windows.h>

#include <algorithm>
#include <cwctype>
#include <fstream>
#include <iterator>

namespace kiki::native::backglass {
namespace {

/* The published document is about 7 MB today; the ceiling leaves room for
 * growth while still refusing a runaway response. */
constexpr std::uint64_t kMaximumDatabaseBytes = 64ULL * 1024 * 1024;

void setError(std::wstring *error, const std::wstring &message) {
    if (error) *error = message;
}

std::wstring stringField(const json::Value &object, const char *key) {
    const json::Value *value = object.find(key);
    if (!value) return {};
    if (value->isString()) return wide(value->string());
    if (value->isNumber()) return wide(value->numberToken());
    return {};
}

int yearField(const json::Value &object) {
    const json::Value *value = object.find("year");
    if (!value) return 0;
    std::int64_t number = 0;
    if (value->isNumber() && value->integer(&number)) return static_cast<int>(number);
    if (value->isString()) {
        const std::string &text = value->string();
        if (text.size() == 4 &&
            std::all_of(text.begin(), text.end(), [](unsigned char c) {
                return std::isdigit(c) != 0;
            }))
            return std::stoi(text);
    }
    return 0;
}

std::uint64_t timestampField(const json::Value &object, const char *key) {
    const json::Value *value = object.find(key);
    std::uint64_t number = 0;
    if (value && value->isNumber() && value->unsignedInteger(&number))
        return number;
    return 0;
}

std::vector<std::wstring> stringList(const json::Value &object,
                                     const char *key) {
    std::vector<std::wstring> result;
    const json::Value *value = object.find(key);
    if (!value || !value->isArray()) return result;
    for (const json::Value &entry : value->array())
        if (entry.isString() && !entry.string().empty())
            result.push_back(wide(entry.string()));
    return result;
}

// Preserve the primary transfer and keep a forum candidate for mirrors
// without a community page. Only URLs for this exact file can contribute.
void releaseUrls(const json::Value &file, BackglassOption &option) {
    const json::Value *urls = file.find("urls");
    if (!urls || !urls->isArray()) return;
    for (const json::Value &entry : urls->array()) {
        if (!entry.isObject()) continue;
        const std::wstring url = stringField(entry, "url");
        if (url.empty()) continue;
        if (option.pageUrl.empty()) option.pageUrl = url;
        if (urls->array().size() == 1) break;
        if (forum::providerForUrl(url) != forum::Provider::None) {
            option.alternatePage = url;
            break;
        }
    }
}

bool parseBackglass(const json::Value &file, const VpsGame &game,
                    BackglassOption *option) {
    if (!file.isObject()) return false;
    option->gameName = game.name;
    option->gameId = game.id;
    option->manufacturer = game.manufacturer;
    option->gameYear = game.year;
    option->fileId = stringField(file, "id");
    option->version = stringField(file, "version");
    option->authors = stringList(file, "authors");
    option->features = stringList(file, "features");
    option->comment = stringField(file, "comment");
    releaseUrls(file, *option);
    option->thumbnailUrl = stringField(file, "imgUrl");
    if (option->thumbnailUrl.empty()) option->thumbnailUrl = game.imageUrl;
    option->updatedAtMs = timestampField(file, "updatedAt");
    if (!option->updatedAtMs)
        option->updatedAtMs = timestampField(file, "createdAt");
    /* Without a page there is nothing to open or download; such rows only
     * clutter the list. */
    return !option->fileId.empty() && !option->pageUrl.empty();
}

/* topperFiles share the b2sFiles row shape, so both columns parse through
 * parseBackglass. The community data sometimes carries the same download
 * page twice, as re-imported entries differing only in id and updatedAt;
 * one page is one download, so same-page rows collapse to the newest
 * entry, keeping the first on a tie. */
void parseFileColumn(const json::Value &entry, const char *key,
                     const VpsGame &game,
                     std::vector<BackglassOption> *rows) {
    const json::Value *files = entry.find(key);
    if (!files || !files->isArray()) return;
    for (const json::Value &file : files->array()) {
        BackglassOption option;
        if (!parseBackglass(file, game, &option)) continue;
        const auto duplicate = std::find_if(
            rows->begin(), rows->end(), [&option](const BackglassOption &row) {
                return row.pageUrl == option.pageUrl;
            });
        if (duplicate == rows->end())
            rows->push_back(std::move(option));
        else if (option.updatedAtMs > duplicate->updatedAtMs)
            *duplicate = std::move(option);
    }
}

std::wstring_view trimmed(std::wstring_view text) {
    while (!text.empty() && std::iswspace(text.front())) text.remove_prefix(1);
    while (!text.empty() && std::iswspace(text.back())) text.remove_suffix(1);
    return text;
}

bool endsWith(const std::wstring &text, std::wstring_view suffix) {
    return text.size() >= suffix.size() &&
           text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

std::wstring formatDate(const SYSTEMTIME &time) {
    wchar_t text[16];
    swprintf_s(text, L"%04u-%02u-%02u", time.wYear, time.wMonth, time.wDay);
    return text;
}

/* The local calendar date a file was last written, or empty when the
 * file cannot be read; the catalog note shows it as the cache date. */
std::wstring localWriteDate(const std::wstring &path) {
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data))
        return {};
    FILETIME local{};
    SYSTEMTIME time{};
    if (!FileTimeToLocalFileTime(&data.ftLastWriteTime, &local) ||
        !FileTimeToSystemTime(&local, &time))
        return {};
    return formatDate(time);
}

bool readFile(const std::wstring &path, std::string *bytes) {
    std::ifstream input(std::filesystem::path(path), std::ios::binary);
    if (!input) return false;
    bytes->assign(std::istreambuf_iterator<char>(input), {});
    return !bytes->empty();
}


}  // namespace

std::wstring foldedForMatch(std::wstring_view text) {
    std::wstring folded;
    folded.reserve(text.size());
    bool pendingSpace = false;
    for (wchar_t character : text) {
        if (std::iswalnum(character)) {
            if (pendingSpace && !folded.empty()) folded.push_back(L' ');
            pendingSpace = false;
            folded.push_back(static_cast<wchar_t>(std::towlower(character)));
        } else {
            pendingSpace = true;
        }
    }
    return folded;
}

std::wstring isoDate(std::uint64_t unixMs) {
    if (!unixMs) return {};
    constexpr std::uint64_t kUnixEpochInFileTime = 116444736000000000ULL;
    ULARGE_INTEGER ticks{};
    ticks.QuadPart = kUnixEpochInFileTime + unixMs * 10'000;
    FILETIME fileTime{};
    fileTime.dwLowDateTime = ticks.LowPart;
    fileTime.dwHighDateTime = ticks.HighPart;
    SYSTEMTIME time{};
    if (!FileTimeToSystemTime(&fileTime, &time)) return {};
    return formatDate(time);
}

std::wstring todayIsoDate() {
    SYSTEMTIME now{};
    GetLocalTime(&now);
    return formatDate(now);
}

std::wstring searchSeed(std::wstring_view gameTitle) {
    std::size_t end = gameTitle.size();
    for (std::size_t index = 0; index < gameTitle.size(); ++index) {
        const wchar_t character = gameTitle[index];
        const bool dash = character == L'-' || character == L'–' ||
                          character == L'—';  // hyphen, en dash, em dash
        const bool setOff =
            (index > 0 && std::iswspace(gameTitle[index - 1])) ||
            (index + 1 < gameTitle.size() && std::iswspace(gameTitle[index + 1]));
        if (character == L':' || (dash && setOff)) {
            end = index;
            break;
        }
    }
    const std::wstring_view seed = trimmed(gameTitle.substr(0, end));
    /* A title that opens with the separator has nothing before it to
     * search for; the whole title is still better than an empty box. */
    return std::wstring(seed.empty() ? trimmed(gameTitle) : seed);
}

std::wstring hostLabel(std::wstring_view pageUrl) {
    const std::size_t scheme = pageUrl.find(L"://");
    if (scheme == std::wstring_view::npos) return {};
    std::wstring_view rest = pageUrl.substr(scheme + 3);
    std::wstring host(rest.substr(0, rest.find_first_of(L"/?#:")));
    for (wchar_t &character : host)
        character = static_cast<wchar_t>(std::towlower(character));
    if (host.rfind(L"www.", 0) == 0) host.erase(0, 4);
    if (host.empty()) return {};
    if (host == L"vpuniverse.com" || endsWith(host, L".vpuniverse.com"))
        return kVpUniverseLabel;
    if (host == L"vpforums.org" || endsWith(host, L".vpforums.org"))
        return L"VPForums";
    return host;
}

bool onVpUniverse(std::wstring_view pageUrl) {
    return hostLabel(pageUrl) == kVpUniverseLabel;
}

bool parseDatabase(std::string_view jsonText, Database *database,
                   std::wstring *error) {
    if (!database) return false;
    database->games.clear();
    json::Value document;
    std::string parseError;
    if (!json::parse(jsonText, &document, &parseError,
                     static_cast<size_t>(kMaximumDatabaseBytes))) {
        setError(error, L"The VPS database is not valid JSON: " +
                            wide(parseError));
        return false;
    }
    if (!document.isArray()) {
        setError(error, L"The VPS database is not a list of games.");
        return false;
    }
    table_permissions::ParentCredits credits;
    for (const json::Value &entry : document.array()) {
        if (!entry.isObject()) continue;
        VpsGame game;
        game.id = stringField(entry, "id");
        game.name = stringField(entry, "name");
        game.manufacturer = stringField(entry, "manufacturer");
        game.year = yearField(entry);
        game.imageUrl = stringField(entry, "imgUrl");
        if (game.name.empty()) continue;
        if (const auto *files = entry.find("tableFiles"); files && files->isArray()) {
            for (const auto &file : files->array()) {
                if (foldedForMatch(stringField(file, "tableFormat")) != L"vpx") continue;
                BackglassOption option;
                const bool downloadable = parseBackglass(file, game, &option);
                credits.record(option.fileId, stringField(file, "parentId"), option.authors);
                if (!downloadable) continue;
                const auto *urls = file.find("urls");
                if (!urls || !urls->isArray()) continue;
                for (const auto &url : urls->array()) {
                    option.pageUrl = stringField(url, "url");
                    if (option.pageUrl.rfind(L"https://", 0) == 0)
                        game.tables.push_back(option);
                }
            }
        }
        parseFileColumn(entry, "b2sFiles", game, &game.backglasses);
        parseFileColumn(entry, "topperFiles", game, &game.toppers);
        if (const auto *files = entry.find("romFiles"); files && files->isArray()) {
            for (const auto &file : files->array()) {
                BackglassOption option;
                if (!parseBackglass(file, game, &option)) continue;
                const auto *urls = file.find("urls");
                if (!urls || !urls->isArray()) continue;
                for (const auto &url : urls->array()) {
                    option.pageUrl = stringField(url, "url");
                    if (forum::providerForUrl(option.pageUrl) != forum::Provider::None)
                        game.roms.push_back(option);
                }
            }
        }
        if (!game.backglasses.empty() || !game.toppers.empty() || !game.roms.empty() || !game.tables.empty())
            database->games.push_back(std::move(game));
    }
    for (auto &game : database->games)
        for (auto &table : game.tables) table.parentAuthors = credits.forFile(table.fileId);
    if (error) error->clear();
    return true;
}

std::wstring romSetName(std::wstring_view version) {
    std::wstring_view name = trimmed(version);
    if (name.size() >= 4 && _wcsicmp(std::wstring(name.substr(name.size() - 4)).c_str(), L".zip") == 0)
        name.remove_suffix(4);
    return std::wstring(trimmed(name));
}

std::vector<BackglassOption> romsFor(const Database &database, std::wstring_view romName) {
    std::vector<BackglassOption> result;
    const std::wstring wanted = romSetName(romName);
    if (wanted.empty()) return result;
    for (const auto &game : database.games) for (const auto &rom : game.roms) {
        if (_wcsicmp(romSetName(rom.version).c_str(), wanted.c_str()) != 0) continue;
        if (std::none_of(result.begin(), result.end(), [&](const auto &row) { return row.pageUrl == rom.pageUrl; }))
            result.push_back(rom);
    }
    return result;
}

std::vector<BackglassOption> searchRoms(const Database &database, std::wstring_view keywords) {
    const std::vector<std::wstring> terms = detail::foldedKeywords(keywords);
    if (terms.empty()) return {};
    std::vector<detail::RankedOption> ranked;
    for (const VpsGame &game : database.games) {
        const std::wstring name = foldedForMatch(game.name);
        const std::wstring manufacturer = foldedForMatch(game.manufacturer);
        const std::wstring year = game.year ? std::to_wstring(game.year) : std::wstring();
        const bool stern = manufacturer == L"stern";
        for (const BackglassOption &rom : game.roms) {
            const std::wstring set = foldedForMatch(romSetName(rom.version));
            std::vector<std::wstring> fields{foldedForMatch(rom.comment)};
            for (const std::wstring &author : rom.authors) fields.push_back(foldedForMatch(author));
            int strongHits = 0;
            bool everyTermFound = true;
            for (const std::wstring &term : terms) {
                if (detail::contains(name, term) || detail::contains(set, term)) {
                    ++strongHits;
                    continue;
                }
                const bool elsewhere = detail::contains(manufacturer, term) ||
                    detail::contains(year, term) ||
                    std::any_of(fields.begin(), fields.end(), [&term](const std::wstring &field) {
                        return detail::contains(field, term);
                    });
                if (!elsewhere) { everyTermFound = false; break; }
            }
            if (!everyTermFound) continue;
            detail::RankedOption candidate;
            candidate.option = rom;
            candidate.score = strongHits * 2 + (stern ? 1 : 0);
            ranked.push_back(std::move(candidate));
        }
    }
    /* romFiles rows are not collapsed per page at parse time the way the
     * b2sFiles columns are; one page is still one download. */
    std::vector<BackglassOption> result;
    for (BackglassOption &row : detail::bestFirst(std::move(ranked), kSearchResultLimit))
        if (std::none_of(result.begin(), result.end(), [&](const auto &seen) { return seen.pageUrl == row.pageUrl; }))
            result.push_back(std::move(row));
    return result;
}

std::vector<BackglassOption> backglassesFor(const Database &database,
                                            std::wstring_view sternTitle,
                                            std::wstring_view edition,
                                            int year) {
    return detail::rankedForRelease(database, &VpsGame::backglasses,
                                    sternTitle, edition, year);
}

std::vector<BackglassOption> searchBackglasses(const Database &database,
                                               std::wstring_view keywords) {
    return detail::searchColumn(database, &VpsGame::backglasses, keywords);
}

std::wstring cachedDatabasePath() {
    const std::wstring root = centralDataRoot();
    if (root.empty()) return {};
    return joinPath(joinPath(root, L"cache"), L"vpsdb.json");
}

bool loadDatabase(Database *database, LoadReport *report, std::wstring *error,
                  const LoadProgress &progress) {
    return detail::loadDatabaseCache(cachedDatabasePath(),
        [&](const std::wstring &partial, std::wstring *fetchError) {
            std::uint64_t downloaded = 0;
            return downloadFile(kVpsDatabaseUrl, partial, kMaximumDatabaseBytes,
                                &downloaded, fetchError, progress);
        }, database, report, error);
}

bool detail::loadDatabaseCache(const std::wstring &cachePath, const DatabaseFetch &fetch,
                               Database *database, LoadReport *report, std::wstring *error) {
    if (!database) return false;
    LoadReport localReport;
    LoadReport &out = report ? *report : localReport;
    out = {};
    if (cachePath.empty()) {
        setError(error, L"The Kiki data folder is unavailable.");
        return false;
    }
    std::string bytes;
    const bool cached = regularFile(cachePath);
    std::error_code ignored;
    std::filesystem::create_directories(
        std::filesystem::path(cachePath).parent_path(), ignored);
    /* The downloader refuses an existing destination, so the transfer lands
     * in a per-thread file and replaces the cache only once complete. */
    const std::wstring partial = cachePath + L"." +
        std::to_wstring(GetCurrentProcessId()) + L"." +
        std::to_wstring(GetCurrentThreadId()) + L".download";
    DeleteFileW(partial.c_str());
    std::wstring fetchError;
    bool fetched = fetch(partial, &fetchError);
    if (fetched) {
        Database parsed;
        std::string fresh;
        if (readFile(partial, &fresh) && parseDatabase(fresh, &parsed, &fetchError) &&
            MoveFileExW(partial.c_str(), cachePath.c_str(),
                        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            *database = std::move(parsed);
            out.cachedOn = localWriteDate(cachePath);
            if (error) error->clear();
            return true;
        }
        if (fetchError.empty())
            fetchError = L"The downloaded VPS database could not be stored.";
        fetched = false;
    }
    DeleteFileW(partial.c_str());
    out.fetchError = fetchError;
    if (cached && readFile(cachePath, &bytes)) {
        out.fromCache = true;
        out.stale = true;
        out.cachedOn = localWriteDate(cachePath);
        return parseDatabase(bytes, database, error);
    }
    setError(error, L"The VPS database could not be downloaded: " + fetchError);
    return false;
}

}  // namespace kiki::native::backglass
