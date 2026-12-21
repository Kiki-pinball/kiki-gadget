#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "WorkbenchDetail.h"

#include "modules/game_import/relink/Relink.h"
#include "modules/game_library/stern/SternReleaseCatalog.h"
#include "../../../core/SignedUpdateContract.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <tuple>

namespace fs = std::filesystem;

namespace kiki::native::workbench {

using namespace detail;

bool parseSternCatalog(std::string_view html, Catalog *catalog,
                       std::wstring *error) {
    if (!catalog) {
        setError(error, L"Catalog destination is missing.");
        return false;
    }
    Catalog parsed;
    parsed.sourceUrl = L"offline-import";
    parsed.retrievedUtc = utcTimestamp();
    const std::array<std::wstring, 7> editions{
        L"Limited Edition", L"Premium", L"Pro", L"LE", L"SLE", L"SE", L"Gold"};
    size_t cursor = 0;
    while (cursor < html.size()) {
        const size_t close = html.find('>', cursor);
        if (close == std::string_view::npos) break;
        const size_t open = html.find('<', close + 1);
        if (open == std::string_view::npos) break;
        const std::wstring text = htmlText(html.substr(close + 1, open - close - 1));
        cursor = open;
        size_t versionPosition = text.find(L" v");
        const size_t upper = text.find(L" V");
        if (versionPosition == std::wstring::npos ||
            (upper != std::wstring::npos && upper < versionPosition))
            versionPosition = upper;
        if (versionPosition == std::wstring::npos) continue;
        size_t versionEnd = 0;
        std::wstring version;
        if (!versionAt(text, versionPosition + 1, &versionEnd, &version)) {
            continue;
        }
        std::wstring label = trim(text.substr(0, versionPosition));
        while (!label.empty() &&
               (label.back() == L'-' || label.back() == L'–' ||
                label.back() == L'—'))
            label = trim(label.substr(0, label.size() - 1));
        std::wstring edition;
        for (const std::wstring &candidate : editions) {
            const std::wstring suffix = L" " + candidate;
            if (label.size() > suffix.size() &&
                lower(label.substr(label.size() - suffix.size())) == lower(suffix)) {
                edition = candidate;
                label = trim(label.substr(0, label.size() - suffix.size()));
                break;
            }
        }
        if (!label.empty() && !edition.empty()) {
            const auto duplicate = std::find_if(
                parsed.entries.begin(), parsed.entries.end(),
                [&](const CatalogEntry &entry) {
                    return lower(entry.title) == lower(label) &&
                           lower(entry.edition) == lower(edition);
                });
            if (duplicate == parsed.entries.end())
                parsed.entries.push_back({label, edition, version});
        }
    }
    if (parsed.entries.empty()) {
        setError(error, L"Stern's page did not contain recognizable game-version metadata; the cached catalog was not replaced.");
        return false;
    }
    *catalog = std::move(parsed);
    if (error) error->clear();
    return true;
}

bool saveCatalogCache(const std::wstring &path, const Catalog &catalog,
                      std::wstring *error) {
    if (catalog.entries.empty()) {
        setError(error, L"An empty Stern catalog cannot replace the cache.");
        return false;
    }
    std::ostringstream output;
    output << "# kiki-stern-catalog/v1\nsource=" << quoted(catalog.sourceUrl)
           << "\nretrieved_utc=" << quoted(catalog.retrievedUtc) << "\n";
    for (const CatalogEntry &entry : catalog.entries)
        output << "entry=" << quoted(entry.title) << '\t' << quoted(entry.edition)
               << '\t' << quoted(entry.version) << '\n';
    const std::wstring temporary = path + L".tmp-" +
        std::to_wstring(GetCurrentProcessId());
    DeleteFileW(temporary.c_str());
    if (!writeNewFile(temporary, output.str(), error)) return false;
    if (MoveFileExW(temporary.c_str(), path.c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return true;
    const DWORD failure = GetLastError();
    DeleteFileW(temporary.c_str());
    setError(error, L"Cannot publish the Stern catalog cache: " +
                        windowsError(failure));
    return false;
}

bool loadCatalogCache(const std::wstring &path, Catalog *catalog,
                      std::wstring *error) {
    if (!catalog || !regularFile(path)) {
        setError(error, L"No Stern catalog cache is available.");
        return false;
    }
    std::ifstream input(fs::path(path), std::ios::binary);
    std::string line;
    Catalog parsed;
    auto unquote = [](std::string value) {
        if (value.size() >= 2 && value.front() == '"' && value.back() == '"')
            value = value.substr(1, value.size() - 2);
        std::string output;
        bool escape = false;
        for (char c : value) {
            if (escape) { output.push_back(c); escape = false; }
            else if (c == '\\') escape = true;
            else output.push_back(c);
        }
        return output;
    };
    if (!std::getline(input, line) || line != "# kiki-stern-catalog/v1") {
        setError(error, L"The Stern catalog cache has an unsupported format.");
        return false;
    }
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("source=", 0) == 0)
            parsed.sourceUrl = wide(unquote(line.substr(7)));
        else if (line.rfind("retrieved_utc=", 0) == 0)
            parsed.retrievedUtc = wide(unquote(line.substr(14)));
        else if (line.rfind("entry=", 0) == 0) {
            const std::string fields = line.substr(6);
            const size_t first = fields.find('\t');
            const size_t second = first == std::string::npos
                                      ? first : fields.find('\t', first + 1);
            if (first != std::string::npos && second != std::string::npos)
                parsed.entries.push_back({
                    wide(unquote(fields.substr(0, first))),
                    wide(unquote(fields.substr(first + 1, second - first - 1))),
                    wide(unquote(fields.substr(second + 1)))});
        }
    }
    if (parsed.entries.empty() || parsed.sourceUrl.empty() ||
        parsed.retrievedUtc.empty()) {
        setError(error, L"The Stern catalog cache is incomplete.");
        return false;
    }
    *catalog = std::move(parsed);
    if (error) error->clear();
    return true;
}

const CatalogEntry *findCatalogEntry(const Catalog &catalog,
                                     std::wstring_view gameId) {
    std::wstring needle = catalogKey(std::wstring(gameId));
    std::wstring edition;
    for (const wchar_t *candidate : {L" limited edition", L" premium", L" pro", L" le", L" sle", L" se"}) {
        const std::wstring suffix(candidate);
        if (needle.size() > suffix.size() &&
            needle.substr(needle.size() - suffix.size()) == suffix) {
            edition = trim(suffix);
            needle = trim(needle.substr(0, needle.size() - suffix.size()));
            break;
        }
    }
    for (const CatalogEntry &entry : catalog.entries) {
        const std::wstring candidateEdition = catalogKey(entry.edition);
        const bool editionMatches = edition.empty() || edition == candidateEdition ||
            (edition == L"le" && candidateEdition == L"limited edition");
        if (editionMatches && catalogKey(entry.title) == needle) return &entry;
    }
    return nullptr;
}

bool catalogIsStale(const Catalog &catalog, std::uint64_t maximumAgeHours) {
    SYSTEMTIME retrieved{};
    if (swscanf_s(catalog.retrievedUtc.c_str(),
                  L"%hu-%hu-%huT%hu:%hu:%huZ", &retrieved.wYear,
                  &retrieved.wMonth, &retrieved.wDay, &retrieved.wHour,
                  &retrieved.wMinute, &retrieved.wSecond) != 6)
        return true;
    FILETIME retrievedFile{}, nowFile{};
    SYSTEMTIME now{};
    GetSystemTime(&now);
    if (!SystemTimeToFileTime(&retrieved, &retrievedFile) ||
        !SystemTimeToFileTime(&now, &nowFile)) return true;
    ULARGE_INTEGER retrievedTicks{}, nowTicks{};
    retrievedTicks.LowPart = retrievedFile.dwLowDateTime;
    retrievedTicks.HighPart = retrievedFile.dwHighDateTime;
    nowTicks.LowPart = nowFile.dwLowDateTime;
    nowTicks.HighPart = nowFile.dwHighDateTime;
    if (nowTicks.QuadPart < retrievedTicks.QuadPart) return true;
    constexpr std::uint64_t ticksPerHour = 60ULL * 60ULL * 10000000ULL;
    return maximumAgeHours == 0 ||
        nowTicks.QuadPart - retrievedTicks.QuadPart >
            maximumAgeHours * ticksPerHour;
}


}  // namespace kiki::native::workbench
