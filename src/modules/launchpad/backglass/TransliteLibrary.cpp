#include "TransliteLibrary.h"

#include "VpsDatabase.h"

#include <algorithm>
#include <array>
#include <cwctype>

namespace kiki::native::backglass {
namespace {

/* The separator that makes the family/variant split unambiguous. */
constexpr std::wstring_view kSeparator = L"__";

/* Every edition token that appears at the end of a Kiki profile id. A closed
 * set, checked against all 30 profiles -- unlike the variant words in a
 * filename, which are open-ended and are never guessed at. */
constexpr std::array<std::wstring_view, 4> kProfileEditions{
    L"le", L"pro", L"premium", L"diamond"};

constexpr std::array<std::wstring_view, 4> kImageExtensions{
    L".webp", L".jpg", L".jpeg", L".png"};

std::wstring lower(std::wstring_view text) {
    std::wstring value(text);
    for (wchar_t &character : value)
        character = static_cast<wchar_t>(std::towlower(character));
    return value;
}

bool endsWith(std::wstring_view text, std::wstring_view suffix) {
    return text.size() >= suffix.size() &&
           text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

std::wstring_view stem(std::wstring_view fileName) {
    const std::size_t dot = fileName.rfind(L'.');
    return dot == std::wstring_view::npos ? fileName : fileName.substr(0, dot);
}

/* "blood_red_kiss" -> "Blood Red Kiss". The same shape the launchpad already
 * uses to turn a game id into something readable. */
std::wstring label(std::wstring_view variant) {
    std::wstring text(variant);
    bool capitalize = true;
    for (wchar_t &character : text) {
        if (character == L'_') {
            character = L' ';
            capitalize = true;
            continue;
        }
        if (capitalize)
            character = static_cast<wchar_t>(std::towupper(character));
        capitalize = false;
    }
    return text;
}

/* An entry becomes an option only when it is a file the filter accepts.
 * A name with no separator is treated as family-only, so a stray old-style
 * name still lists instead of vanishing. */
bool describe(const DriveEntry &entry, LibraryFileFilter accepted,
              TransliteOption *option) {
    if (entry.folder || !accepted(entry.name)) return false;
    const std::wstring name = lower(stem(entry.name));
    const std::size_t split = name.find(kSeparator);
    option->file = entry;
    if (split == std::wstring::npos) {
        option->family = name;
        option->variant.clear();
    } else {
        option->family = name.substr(0, split);
        option->variant = name.substr(split + kSeparator.size());
    }
    option->variantLabel = label(option->variant);
    return true;
}

}  // namespace

bool isTransliteImage(std::wstring_view fileName) {
    const std::wstring name = lower(fileName);
    return std::any_of(kImageExtensions.begin(), kImageExtensions.end(),
                       [&](std::wstring_view extension) {
                           return endsWith(name, extension);
                       });
}

std::wstring libraryFolderId(const std::vector<DriveEntry> &rootEntries,
                             std::wstring_view folderName) {
    const std::wstring wanted = lower(folderName);
    for (const DriveEntry &entry : rootEntries)
        if (entry.folder && lower(entry.name) == wanted) return entry.id;
    return {};
}

std::wstring transliteFolderId(const std::vector<DriveEntry> &rootEntries) {
    return libraryFolderId(rootEntries, kTransliteFolderName);
}

std::wstring editionOf(std::wstring_view gameId) {
    const std::wstring name = lower(gameId);
    for (std::wstring_view edition : kProfileEditions) {
        if (name.size() > edition.size() + 1 &&
            endsWith(name, std::wstring(L"_") + std::wstring(edition)))
            return std::wstring(edition);
    }
    return {};
}

std::wstring familyOf(std::wstring_view gameId) {
    const std::wstring name = lower(gameId);
    const std::wstring edition = editionOf(name);
    if (edition.empty()) return name;
    return name.substr(0, name.size() - edition.size() - 1);
}

std::vector<TransliteOption> libraryOptionsFor(
    const std::vector<DriveEntry> &files, std::wstring_view gameId,
    LibraryFileFilter accepted) {
    const std::wstring family = familyOf(gameId);
    const std::wstring edition = editionOf(gameId);
    std::vector<TransliteOption> options;
    if (family.empty()) return options;

    for (const DriveEntry &entry : files) {
        TransliteOption option;
        if (!describe(entry, accepted, &option)) continue;
        /* Exact family only. "jurassic_park" and "jurassic_park_the_pin"
         * are different machines and must never see each other's art. */
        if (option.family != family) continue;
        option.matchesEdition = !edition.empty() && option.variant == edition;
        options.push_back(std::move(option));
    }

    std::sort(options.begin(), options.end(),
              [](const TransliteOption &left, const TransliteOption &right) {
                  if (left.matchesEdition != right.matchesEdition)
                      return left.matchesEdition;
                  return left.variant < right.variant;
              });
    return options;
}

std::vector<TransliteOption> allLibraryOptions(
    const std::vector<DriveEntry> &files, LibraryFileFilter accepted) {
    std::vector<TransliteOption> options;
    for (const DriveEntry &entry : files) {
        TransliteOption option;
        if (describe(entry, accepted, &option))
            options.push_back(std::move(option));
    }
    std::sort(options.begin(), options.end(),
              [](const TransliteOption &left, const TransliteOption &right) {
                  if (left.family != right.family) return left.family < right.family;
                  return left.variant < right.variant;
              });
    return options;
}

std::vector<TransliteOption> searchLibraryOptions(
    const std::vector<DriveEntry> &files, std::wstring_view keywords,
    LibraryFileFilter accepted) {
    /* The query split on whitespace and folded like the spreadsheet
     * search folds its fields, so one typed word means the same thing to
     * both halves of the list. */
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
    if (terms.empty()) return {};

    std::vector<TransliteOption> options = allLibraryOptions(files, accepted);
    options.erase(
        std::remove_if(options.begin(), options.end(),
                       [&terms](const TransliteOption &option) {
                           /* Folding turns the name's underscores into
                            * spaces, so "star wars" matches "star_wars". */
                           const std::wstring text = foldedForMatch(
                               option.family + L" " + option.variant);
                           return std::any_of(
                               terms.begin(), terms.end(),
                               [&text](const std::wstring &term) {
                                   return text.find(term) == std::wstring::npos;
                               });
                       }),
        options.end());
    return options;
}

std::vector<TransliteOption> translitesFor(const std::vector<DriveEntry> &files,
                                           std::wstring_view gameId) {
    return libraryOptionsFor(files, gameId, &isTransliteImage);
}

std::vector<TransliteOption> allTranslites(const std::vector<DriveEntry> &files) {
    return allLibraryOptions(files, &isTransliteImage);
}

std::vector<TransliteOption> searchTranslites(const std::vector<DriveEntry> &files,
                                              std::wstring_view keywords) {
    return searchLibraryOptions(files, keywords, &isTransliteImage);
}

}  // namespace kiki::native::backglass
