#include "DriveFolderListing.h"

#include <algorithm>
#include <chrono>
#include <cwctype>

namespace kiki::native::drive_tables {
namespace {

constexpr std::string_view kDataId = "data-id=\"";
constexpr std::string_view kTooltip = "data-tooltip=\"";
constexpr std::wstring_view kShortcutMarker = L" Shortcut to ";

/* The kind words Drive appends to a tooltip after the name. Folder kinds
 * mark the entry as a folder; the file kinds are stripped, longest first so
 * "Compressed archive" is not mistaken for a name ending in "archive". */
constexpr std::wstring_view kFolderKinds[] = {L"Shared folder", L"Folder"};
constexpr std::wstring_view kFileKinds[] = {
    L"Compressed archive", L"Google Apps Script", L"Google Drawings",
    L"Google Sheets",      L"Google Slides",      L"Google Forms",
    L"Google Sites",       L"Google Docs",        L"Markdown",
    L"Unknown",            L"Binary",             L"Image",
    L"Video",              L"Audio",              L"Text",
    L"PDF",                L"Zip"};

constexpr std::wstring_view kCompanionExtensions[] = {L".ini", L".vbs",
                                                      L".directb2s", L".scv", L".nix"};

/* A title that returns as a distinct "<title> remastered" game in `year`.
 * Both are folded titles; `spaced` is an optional punctuation variant of
 * `title` that folds to it ("a b" for "ab"). An edition adds its rows
 * through KIKI_DRIVE_TITLE_CATALOG; the null row ends the list. */
struct RemasteredTitle {
    const wchar_t *title;
    const wchar_t *spaced;
    int year;
};
constexpr RemasteredTitle kRemasteredTitles[] = {
#ifdef KIKI_DRIVE_TITLE_CATALOG
#include KIKI_DRIVE_TITLE_CATALOG
#endif
    {nullptr, nullptr, 0},
};

/* Drive ids are 10+ characters of [A-Za-z0-9_-]; anything else in a data-id
 * attribute is page furniture, not an entry. */
bool validDriveId(std::string_view value) {
    if (value.size() < 10) return false;
    for (char character : value) {
        const bool ok = (character >= 'A' && character <= 'Z') ||
                        (character >= 'a' && character <= 'z') ||
                        (character >= '0' && character <= '9') ||
                        character == '_' || character == '-';
        if (!ok) return false;
    }
    return true;
}

void appendCodePoint(std::wstring *out, std::uint32_t codePoint) {
    if (codePoint > 0x10FFFF || (codePoint >= 0xD800 && codePoint <= 0xDFFF))
        codePoint = 0xFFFD;
    if (codePoint < 0x10000) {
        out->push_back(static_cast<wchar_t>(codePoint));
        return;
    }
    codePoint -= 0x10000;
    out->push_back(static_cast<wchar_t>(0xD800 + (codePoint >> 10)));
    out->push_back(static_cast<wchar_t>(0xDC00 + (codePoint & 0x3FF)));
}

/* The entity text between '&' and ';'. Named entities cover what Drive
 * emits for file names; numeric forms cover everything else. */
bool decodeEntity(std::string_view entity, std::uint32_t *codePoint) {
    if (entity == "amp") { *codePoint = '&'; return true; }
    if (entity == "quot") { *codePoint = '"'; return true; }
    if (entity == "apos") { *codePoint = '\''; return true; }
    if (entity == "lt") { *codePoint = '<'; return true; }
    if (entity == "gt") { *codePoint = '>'; return true; }
    if (entity == "nbsp") { *codePoint = ' '; return true; }
    if (entity.size() < 2 || entity[0] != '#') return false;
    const bool hex = entity[1] == 'x' || entity[1] == 'X';
    const std::string_view digits = entity.substr(hex ? 2 : 1);
    if (digits.empty() || digits.size() > 7) return false;
    std::uint32_t value = 0;
    for (char digit : digits) {
        int nibble;
        if (digit >= '0' && digit <= '9') nibble = digit - '0';
        else if (hex && digit >= 'a' && digit <= 'f') nibble = digit - 'a' + 10;
        else if (hex && digit >= 'A' && digit <= 'F') nibble = digit - 'A' + 10;
        else return false;
        value = value * (hex ? 16 : 10) + static_cast<std::uint32_t>(nibble);
    }
    *codePoint = value;
    return true;
}

/* UTF-8 attribute text with HTML entities, decoded in one pass so a numeric
 * entity and a raw multi-byte character land the same way. */
std::wstring decodeAttribute(std::string_view text) {
    std::wstring out;
    out.reserve(text.size());
    for (std::size_t index = 0; index < text.size();) {
        const auto byte = static_cast<unsigned char>(text[index]);
        if (byte == '&') {
            const std::size_t end = text.find(';', index);
            std::uint32_t codePoint = 0;
            if (end != std::string_view::npos && end - index <= 10 &&
                decodeEntity(text.substr(index + 1, end - index - 1),
                             &codePoint)) {
                appendCodePoint(&out, codePoint);
                index = end + 1;
                continue;
            }
            out.push_back(L'&');
            ++index;
            continue;
        }
        std::uint32_t codePoint = byte;
        std::size_t length = 1;
        if (byte >= 0x80) {
            if ((byte & 0xE0) == 0xC0) { codePoint = byte & 0x1F; length = 2; }
            else if ((byte & 0xF0) == 0xE0) { codePoint = byte & 0x0F; length = 3; }
            else if ((byte & 0xF8) == 0xF0) { codePoint = byte & 0x07; length = 4; }
            else length = 0;
        }
        bool valid = length > 0 && index + length <= text.size();
        for (std::size_t extra = 1; valid && extra < length; ++extra) {
            const auto continuation =
                static_cast<unsigned char>(text[index + extra]);
            if ((continuation & 0xC0) != 0x80) valid = false;
            else codePoint = (codePoint << 6) | (continuation & 0x3F);
        }
        if (!valid) {
            appendCodePoint(&out, 0xFFFD);
            ++index;
            continue;
        }
        appendCodePoint(&out, codePoint);
        index += length;
    }
    return out;
}

bool endsWith(std::wstring_view text, std::wstring_view suffix) {
    return text.size() >= suffix.size() &&
           text.substr(text.size() - suffix.size()) == suffix;
}

bool endsWithIgnoringCase(std::wstring_view text, std::wstring_view suffix) {
    if (text.size() < suffix.size()) return false;
    return sameName(text.substr(text.size() - suffix.size()), suffix);
}

/* Splits "<name> <kind>" into the entry. False for shortcuts. */
bool entryFromTooltip(const std::wstring &tooltip, DriveEntry *entry) {
    if (tooltip.find(kShortcutMarker) != std::wstring::npos) return false;
    for (std::wstring_view kind : kFolderKinds) {
        if (tooltip.size() > kind.size() + 1 &&
            endsWith(tooltip, kind) &&
            tooltip[tooltip.size() - kind.size() - 1] == L' ') {
            entry->name = tooltip.substr(0, tooltip.size() - kind.size() - 1);
            entry->folder = true;
            return true;
        }
    }
    entry->folder = false;
    for (std::wstring_view kind : kFileKinds) {
        if (tooltip.size() > kind.size() + 1 &&
            endsWith(tooltip, kind) &&
            tooltip[tooltip.size() - kind.size() - 1] == L' ') {
            entry->name = tooltip.substr(0, tooltip.size() - kind.size() - 1);
            return true;
        }
    }
    /* An unrecognised kind word is kept rather than guessed at: a wrong
     * strip would corrupt the download's file name. */
    entry->name = tooltip;
    return true;
}

std::wstring lowered(std::wstring_view text) {
    std::wstring result(text);
    for (wchar_t &character : result)
        character = static_cast<wchar_t>(std::towlower(character));
    return result;
}

/* Digit runs compare numerically so v1.10 follows v1.9; letters compare
 * case-insensitively. Negative, zero or positive like strcmp. */
int naturalCompare(std::wstring_view left, std::wstring_view right) {
    std::size_t leftIndex = 0, rightIndex = 0;
    while (leftIndex < left.size() && rightIndex < right.size()) {
        const wchar_t a = left[leftIndex], b = right[rightIndex];
        if (std::iswdigit(a) && std::iswdigit(b)) {
            std::size_t leftEnd = leftIndex, rightEnd = rightIndex;
            while (leftEnd < left.size() && std::iswdigit(left[leftEnd])) ++leftEnd;
            while (rightEnd < right.size() && std::iswdigit(right[rightEnd])) ++rightEnd;
            std::wstring_view leftRun = left.substr(leftIndex, leftEnd - leftIndex);
            std::wstring_view rightRun = right.substr(rightIndex, rightEnd - rightIndex);
            while (leftRun.size() > 1 && leftRun[0] == L'0') leftRun.remove_prefix(1);
            while (rightRun.size() > 1 && rightRun[0] == L'0') rightRun.remove_prefix(1);
            if (leftRun.size() != rightRun.size())
                return leftRun.size() < rightRun.size() ? -1 : 1;
            const int order = leftRun.compare(rightRun);
            if (order) return order;
            leftIndex = leftEnd;
            rightIndex = rightEnd;
            continue;
        }
        const wchar_t la = static_cast<wchar_t>(std::towlower(a));
        const wchar_t lb = static_cast<wchar_t>(std::towlower(b));
        if (la != lb) return la < lb ? -1 : 1;
        ++leftIndex;
        ++rightIndex;
    }
    if (leftIndex < left.size()) return 1;
    if (rightIndex < right.size()) return -1;
    return 0;
}

/* The Latin-1 letters with diacritics (both cases) reduced to their base
 * letters, by code point so the result does not depend on the C locale or
 * the source file's encoding. Empty for any other character. */
std::wstring_view latinBase(wchar_t character) {
    const unsigned code = static_cast<unsigned>(character);
    const auto within = [code](unsigned low, unsigned high) {
        return code >= low && code <= high;
    };
    if (within(0x00C0, 0x00C5) || within(0x00E0, 0x00E5)) return L"a";
    if (code == 0x00C6 || code == 0x00E6) return L"ae";
    if (code == 0x00C7 || code == 0x00E7) return L"c";
    if (within(0x00C8, 0x00CB) || within(0x00E8, 0x00EB)) return L"e";
    if (within(0x00CC, 0x00CF) || within(0x00EC, 0x00EF)) return L"i";
    if (code == 0x00D1 || code == 0x00F1) return L"n";
    if (within(0x00D2, 0x00D6) || within(0x00F2, 0x00F6) ||
        code == 0x00D8 || code == 0x00F8)
        return L"o";
    if (code == 0x0152 || code == 0x0153) return L"oe";
    if (within(0x00D9, 0x00DC) || within(0x00F9, 0x00FC)) return L"u";
    if (code == 0x00DD || code == 0x00FD || code == 0x00FF) return L"y";
    if (code == 0x00DF) return L"ss";
    return {};
}

/* Lower case, Latin diacritics dropped, "&" read as "and", every other
 * punctuation mark turned into a space, spaces collapsed. What is left is
 * what two people would agree is "the same name". */
std::wstring folded(std::wstring_view text) {
    std::wstring result;
    bool pendingSpace = false;
    const auto push = [&](std::wstring_view piece) {
        if (pendingSpace && !result.empty()) result.push_back(L' ');
        pendingSpace = false;
        result.append(piece);
    };
    for (wchar_t raw : text) {
        const std::wstring_view base = latinBase(raw);
        if (!base.empty()) {
            push(base);
            continue;
        }
        if (raw == L'&') {
            pendingSpace = true;
            push(L"and");
            pendingSpace = true;
            continue;
        }
        const wchar_t character = static_cast<wchar_t>(std::towlower(raw));
        if (std::iswalnum(character))
            push(std::wstring_view(&character, 1));
        else
            pendingSpace = true;
    }
    return result;
}

/* Editions as the app names them and as folder names spell them, reduced
 * to one key each; empty for a word that is not an edition. */
std::wstring editionKey(std::wstring_view word) {
    if (word == L"le") return L"le";
    if (word == L"pro") return L"pro";
    if (word == L"pre" || word == L"prem" || word == L"premium") return L"premium";
    return {};
}

struct FolderName {
    std::wstring body;   // "Foo Fighters LE", the part before the parentheses
    int year = 0;        // from "(Stern 2023)" or "(2025)"
    bool stern = false;  // the parentheses name Stern
};

FolderName parseFolderName(std::wstring_view name) {
    FolderName parsed;
    const std::size_t open = name.rfind(L'(');
    if (open == std::wstring_view::npos || name.back() != L')') {
        parsed.body = std::wstring(name);
        return parsed;
    }
    parsed.body = std::wstring(name.substr(0, open));
    while (!parsed.body.empty() && parsed.body.back() == L' ')
        parsed.body.pop_back();
    const std::wstring inside =
        folded(name.substr(open + 1, name.size() - open - 2));
    std::size_t start = 0;
    while (start < inside.size()) {
        std::size_t end = inside.find(L' ', start);
        if (end == std::wstring::npos) end = inside.size();
        const std::wstring_view word(inside.data() + start, end - start);
        const bool digits = std::all_of(word.begin(), word.end(), [](wchar_t c) {
            return c >= L'0' && c <= L'9';
        });
        if (word == L"stern") parsed.stern = true;
        else if (word.size() == 4 && digits)
            parsed.year = std::stoi(std::wstring(word));
        start = end + 1;
    }
    return parsed;
}

/* Title and edition keys for the game, derived from the game id when the
 * catalog gave no title ("foo_fighters_le" reads as "foo fighters" + LE). */
struct WantedName {
    std::wstring title;
    std::wstring edition;
};

WantedName wantedName(const GameKey &game) {
    WantedName wanted;
    wanted.title = folded(game.title);
    wanted.edition = editionKey(folded(game.edition));
    if (!wanted.title.empty()) {
        const auto space = wanted.title.rfind(L' ');
        if (space != std::wstring::npos) {
            const auto suffix = editionKey(wanted.title.substr(space + 1));
            if (!suffix.empty() && (wanted.edition.empty() || suffix == wanted.edition)) {
                wanted.edition = suffix;
                wanted.title.resize(space);
            }
        }
        return wanted;
    }
    const std::wstring fromId = folded(game.gameId);
    const std::size_t lastSpace = fromId.rfind(L' ');
    if (lastSpace != std::wstring::npos) {
        wanted.edition = editionKey(fromId.substr(lastSpace + 1));
        wanted.title = wanted.edition.empty() ? fromId : fromId.substr(0, lastSpace);
    } else {
        wanted.title = fromId;
    }
    return wanted;
}

}  // namespace

std::vector<DriveEntry> parseFolderPage(std::string_view html) {
    std::vector<DriveEntry> entries;
    std::size_t cursor = 0;
    while ((cursor = html.find(kDataId, cursor)) != std::string_view::npos) {
        const std::size_t idStart = cursor + kDataId.size();
        const std::size_t idEnd = html.find('"', idStart);
        if (idEnd == std::string_view::npos) break;
        const std::string_view id = html.substr(idStart, idEnd - idStart);
        cursor = idEnd;
        /* The tooltip belongs to this entry only when it comes before the
         * next data-id; a far-away tooltip is some other element's. */
        const std::size_t nextId = html.find(kDataId, idEnd);
        const std::size_t tooltip = html.find(kTooltip, idEnd);
        if (!validDriveId(id) || tooltip == std::string_view::npos ||
            (nextId != std::string_view::npos && tooltip > nextId) ||
            tooltip - idEnd > 2048)
            continue;
        const std::size_t nameStart = tooltip + kTooltip.size();
        const std::size_t nameEnd = html.find('"', nameStart);
        if (nameEnd == std::string_view::npos || nameEnd - nameStart > 512)
            continue;
        DriveEntry entry;
        entry.id = decodeAttribute(id);
        if (std::any_of(entries.begin(), entries.end(),
                        [&](const DriveEntry &seen) { return seen.id == entry.id; }))
            continue;
        if (!entryFromTooltip(
                decodeAttribute(html.substr(nameStart, nameEnd - nameStart)),
                &entry) ||
            entry.name.empty())
            continue;
        entries.push_back(std::move(entry));
    }
    return entries;
}

std::wstring folderPageUrl(std::wstring_view folderId) {
    std::wstring url = L"https://drive.google.com/drive/folders/";
    url.append(folderId);
    return url;
}

std::vector<TableOffer> tableOffers(const std::vector<DriveEntry> &files) {
    std::vector<TableOffer> offers;
    for (const DriveEntry &file : files) {
        if (file.folder || !endsWithIgnoringCase(file.name, L".vpx")) continue;
        TableOffer offer;
        offer.table = file;
        const std::wstring_view stem =
            std::wstring_view(file.name).substr(0, file.name.size() - 4);
        for (std::wstring_view extension : kCompanionExtensions) {
            const DriveEntry *match = nullptr;
            size_t matches = 0;
            const DriveEntry *exact = nullptr;
            size_t exactMatches = 0;
            for (const DriveEntry &candidate : files) {
                if (candidate.folder ||
                    candidate.name.size() != stem.size() + extension.size() ||
                    !sameName(std::wstring_view(candidate.name).substr(0, stem.size()), stem) ||
                    !endsWithIgnoringCase(candidate.name, extension))
                    continue;
                match = &candidate;
                ++matches;
                if (std::wstring_view(candidate.name).substr(0, stem.size()) == stem) {
                    exact = &candidate;
                    ++exactMatches;
                }
            }
            if (exactMatches == 1) offer.companions.push_back(*exact);
            else if (exactMatches == 0 && matches == 1) offer.companions.push_back(*match);
        }
        offers.push_back(std::move(offer));
    }
    std::stable_sort(offers.begin(), offers.end(),
                     [](const TableOffer &left, const TableOffer &right) {
                         return naturalCompare(left.table.name,
                                               right.table.name) > 0;
                     });
    return offers;
}

std::wstring companionSummary(const TableOffer &offer) {
    if (offer.companions.empty()) return L"table only";
    std::wstring summary = L"with ";
    for (std::size_t index = 0; index < offer.companions.size(); ++index) {
        const std::wstring &name = offer.companions[index].name;
        const std::size_t dot = name.rfind(L'.');
        if (index) summary += L", ";
        summary += dot == std::wstring::npos ? name : lowered(name.substr(dot));
    }
    return summary;
}

std::vector<DriveEntry> gameFolders(const std::vector<DriveEntry> &rootEntries) {
    std::vector<DriveEntry> folders;
    for (const DriveEntry &entry : rootEntries)
        if (entry.folder && !entry.name.empty() && entry.name[0] != L'_')
            folders.push_back(entry);
    std::stable_sort(folders.begin(), folders.end(),
                     [](const DriveEntry &left, const DriveEntry &right) {
                         return naturalCompare(left.name, right.name) < 0;
                     });
    return folders;
}

/* The words of a folded name, so informal folder names can be compared
 * word by word ("james bond 60th" against "james bond 007 60th
 * anniversary"). */
std::vector<std::wstring> words(const std::wstring &foldedText) {
    std::vector<std::wstring> result;
    std::size_t start = 0;
    while (start < foldedText.size()) {
        std::size_t end = foldedText.find(L' ', start);
        if (end == std::wstring::npos) end = foldedText.size();
        if (end > start) result.push_back(foldedText.substr(start, end - start));
        start = end + 1;
    }
    return result;
}

/* True when every word of the folder's title appears in the game's title,
 * and the folder says enough to be more than a coincidence: at least two
 * words, or the game's whole title. */
bool folderWordsWithinTitle(const std::wstring &folderTitle,
                            const std::wstring &gameTitle) {
    const std::vector<std::wstring> folder = words(folderTitle);
    const std::vector<std::wstring> title = words(gameTitle);
    if (folder.empty() || (folder.size() < 2 && folder.size() != title.size()))
        return false;
    for (const std::wstring &word : folder)
        if (std::find(title.begin(), title.end(), word) == title.end())
            return false;
    return true;
}

int folderMatchScore(const std::wstring &folderName, const GameKey &game) {
    if (!game.title.empty() && !game.edition.empty() && game.year) {
        const std::wstring stem = game.title + L" " + game.edition + L" (";
        const std::wstring year = std::to_wstring(game.year) + L")";
        if (folderName == stem + L"Stern " + year || folderName == stem + year)
            return 100;
    }
    const WantedName wanted = wantedName(game);
    if (wanted.title.empty()) return 0;
    const FolderName parsed = parseFolderName(folderName);
    const std::wstring body = folded(parsed.body);
    if (body.empty()) return 0;

    std::wstring folderTitle = body;
    std::wstring folderEdition;
    const std::size_t lastSpace = body.rfind(L' ');
    if (lastSpace != std::wstring::npos) {
        folderEdition = editionKey(body.substr(lastSpace + 1));
        if (!folderEdition.empty()) folderTitle = body.substr(0, lastSpace);
    }

    // A remastered title must not collapse into the original game's identity.
    // A plain folder name needs the remaster year to mean the remaster.
    for (const RemasteredTitle &entry : kRemasteredTitles) {
        if (!entry.title) break;
        const std::wstring original = entry.title;
        const std::wstring remaster = original + L" remastered";
        const auto canonical = [&](std::wstring title) {
            const std::wstring spaced = entry.spaced ? entry.spaced : L"";
            if (!spaced.empty() && (title == spaced || title.rfind(spaced + L" ", 0) == 0))
                title.replace(0, spaced.size(), original);
            return title;
        };
        const auto wantedTitle = canonical(wanted.title);
        if (wantedTitle != original && wantedTitle != remaster) continue;
        const auto folderCanonical = canonical(folderTitle);
        if (folderCanonical != original && folderCanonical != remaster) return 0;
        const auto id = canonical(folded(game.gameId));
        const bool remastered = wantedTitle == remaster || game.year == entry.year ||
            id == remaster || id == remaster + L" le";
        if (remastered) {
            if (parsed.year && parsed.year != entry.year) return 0;
            if (folderCanonical != remaster && parsed.year != entry.year) return 0;
        } else if (folderCanonical == remaster || parsed.year == entry.year ||
                   (game.year && parsed.year && game.year != parsed.year)) return 0;
        return (folderEdition == wanted.edition && !wanted.edition.empty() ? 80 : 60) +
            (parsed.year == (remastered ? entry.year : game.year) && parsed.year ? 10 : 0);
    }

    /* Drive folders are often named without Stern's subtitle ("Dungeons
     * and Dragons" for "Dungeons & Dragons: The Tyrant's Eye"), so the
     * title before the colon is a second, slightly weaker, thing to match. */
    const std::size_t colon = game.title.find(L':');
    const std::wstring shortTitle =
        colon == std::wstring::npos ? std::wstring()
                                    : folded(game.title.substr(0, colon));
    const auto editionScore = [&](int exact, int oneSided, int other) {
        if (!wanted.edition.empty() && folderEdition == wanted.edition)
            return exact;
        if (folderEdition.empty() || wanted.edition.empty())
            return oneSided;  // one side does not name an edition
        return other;         // the same title in another edition
    };
    /* Punctuation folds to spaces, so "AB" and "A/B" must also meet when
     * one side drops the separator ("ab" against "a b"). */
    const auto compact = [](std::wstring text) {
        text.erase(std::remove(text.begin(), text.end(), L' '), text.end());
        return text;
    };
    int score = 0;
    if (folderTitle == wanted.title ||
        (!folderTitle.empty() && compact(folderTitle) == compact(wanted.title))) {
        score = editionScore(80, 60, 40);
    } else if (body == wanted.title) {
        score = 60;  // the title itself ends in an edition-looking word
    } else if (!shortTitle.empty() && folderTitle == shortTitle) {
        score = editionScore(70, 50, 30);
    } else if (folderWordsWithinTitle(folderTitle, wanted.title)) {
        /* An informal folder name that uses some of the title's words
         * ("James Bond 60th" for "James Bond 007 60th Anniversary"). */
        score = editionScore(60, 45, 25);
    } else {
        return 0;
    }
    if (game.year && parsed.year == game.year) score += 10;
    return score;
}

int tableFolderMatchScore(const std::wstring &folderName, const GameKey &game) {
    auto matchingGame = game;
    // Uncatalogued VPX cards can carry the year only in their folder label.
    if (!matchingGame.year && !game.title.empty() && game.title.back() == L')') {
        const auto label = parseFolderName(game.title);
        if (label.year) {
            matchingGame.title = label.body;
            matchingGame.year = label.year;
        }
    }
    const auto parsed = parseFolderName(folderName);
    if (matchingGame.year && parsed.year && matchingGame.year != parsed.year) return 0;
    const auto wanted = wantedName(matchingGame);
    const auto body = folded(parsed.body);
    const auto space = body.rfind(L' ');
    const auto edition = space == std::wstring::npos ? std::wstring() : editionKey(body.substr(space + 1));
    if (!wanted.edition.empty() && !edition.empty() &&
        (wanted.edition == L"pro") != (edition == L"pro")) return 0;
    matchingGame.title = wanted.title;
    if ((wanted.edition == L"premium" || wanted.edition == L"le") &&
        (edition == L"premium" || edition == L"le")) matchingGame.edition = edition;
    return folderMatchScore(folderName, matchingGame);
}

int bestFolderIndex(const std::vector<DriveEntry> &folders,
                    const GameKey &game) {
    int best = -1;
    int bestScore = 0;
    bool tied = false;
    for (std::size_t index = 0; index < folders.size(); ++index) {
        const int score = tableFolderMatchScore(folders[index].name, game);
        if (score > bestScore) {
            bestScore = score;
            best = static_cast<int>(index);
            tied = false;
        } else if (score > 0 && score == bestScore) {
            tied = true;
        }
    }
    return tied ? -1 : best;
}

bool showTableFolder(const SharedGameFolders &listing, const GameKey &game, bool knownSpike) {
    if (!listing.valid()) return false;
    if (listing.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return knownSpike;
    const auto &result = listing.get();
    return result.error.empty() && bestFolderIndex(result.folders, game) >= 0;
}

std::wstring unmatchedFolderNotice(const std::vector<DriveEntry> &folders,
                                  const GameKey &game) {
    for (const auto &folder : folders)
        if (tableFolderMatchScore(folder.name, game) > 0)
            return L"More than one shared folder matches this game. Choose a folder above.";
    return L"No table for this game is shared with your Google account.\r\n"
           L"You can still download the ROM and use Run ROM.";
}

std::wstring sizeText(std::uint64_t bytes) {
    const auto oneDecimal = [](std::uint64_t value, std::uint64_t unit) {
        const std::uint64_t tenths = (value * 10 + unit / 2) / unit;
        return std::to_wstring(tenths / 10) + L"." + std::to_wstring(tenths % 10);
    };
    constexpr std::uint64_t kKilobyte = 1024;
    constexpr std::uint64_t kMegabyte = kKilobyte * 1024;
    constexpr std::uint64_t kGigabyte = kMegabyte * 1024;
    if (bytes < kMegabyte)
        return std::to_wstring((bytes + kKilobyte / 2) / kKilobyte) + L" KB";
    if (bytes < kGigabyte) return oneDecimal(bytes, kMegabyte) + L" MB";
    return oneDecimal(bytes, kGigabyte) + L" GB";
}

bool sameName(std::wstring_view left, std::wstring_view right) {
    return left.size() == right.size() &&
           std::equal(left.begin(), left.end(), right.begin(),
                      [](wchar_t a, wchar_t b) {
                          return std::towlower(a) == std::towlower(b);
                      });
}

}  // namespace kiki::native::drive_tables
