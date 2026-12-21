#include "TopperLibrary.h"

#include <array>
#include <cwctype>

namespace kiki::native::backglass {
namespace {

/* The video containers the separately shipped Kiki VPX plugin decodes; the
 * image set matches the translite library, which the plugin also decodes
 * for TopperImage. */
constexpr std::array<std::wstring_view, 3> kVideoExtensions{
    L".mp4", L".m4v", L".mov"};

std::wstring lowered(std::wstring_view text) {
    std::wstring value(text);
    for (wchar_t &character : value)
        character = static_cast<wchar_t>(std::towlower(character));
    return value;
}

bool endsWith(std::wstring_view text, std::wstring_view suffix) {
    return text.size() >= suffix.size() &&
           text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

std::wstring_view stemOf(std::wstring_view fileName) {
    const std::size_t dot = fileName.rfind(L'.');
    return dot == std::wstring_view::npos ? fileName : fileName.substr(0, dot);
}

/* The extension without its dot, lowercased: "Venom__le.MP4" -> "mp4". */
std::wstring extensionOf(std::wstring_view fileName) {
    const std::size_t dot = fileName.rfind(L'.');
    if (dot == std::wstring_view::npos) return {};
    return lowered(fileName.substr(dot + 1));
}

}  // namespace

std::wstring topperFolderId(const std::vector<DriveEntry> &rootEntries) {
    return libraryFolderId(rootEntries, kTopperFolderName);
}

std::vector<TransliteOption> kikiTopperChoices(
    const std::vector<DriveEntry> &files, std::wstring_view gameId, bool builtIn) {
    const auto family = familyOf(gameId);
    const std::wstring name = family == L"dungeons_and_dragons" ? L"Dungeons & Dragons"
        : family == L"venom" ? L"Venom" : L"";
    if (name.empty()) return {};
    TransliteOption choice;
    if (!builtIn) {
        // Venom's artwork frames its live screen; it is an implementation
        // resource, not a separate static-image choice.
        if (family != L"venom") return {};
        bool found = false;
        for (const auto &option : libraryToppersFor(files, gameId)) {
            if ((option.matchesEdition || option.variant == L"default") &&
                isTopperLibraryImage(option.file.name)) {
                choice = option;
                found = true;
                break;
            }
        }
        if (!found) return {};
    }
    choice.kikiTopper = true;
    choice.family = name;
    choice.variantLabel = name + L" Kiki Topper";
    return {choice};
}

bool isTopperLibraryImage(std::wstring_view fileName) {
    /* The same decodable set as the translite library. */
    return isTransliteImage(fileName);
}

bool isTopperLibraryVideo(std::wstring_view fileName) {
    const std::wstring name = lowered(fileName);
    for (std::wstring_view extension : kVideoExtensions)
        if (endsWith(name, extension)) return true;
    return false;
}

bool isTopperLibraryMedia(std::wstring_view fileName) {
    return isTopperLibraryImage(fileName) || isTopperLibraryVideo(fileName);
}

const DriveEntry *topperCompanionFor(const std::vector<DriveEntry> &files,
                                     std::wstring_view mediaFileName) {
    const std::wstring wanted = lowered(stemOf(mediaFileName)) + L".ini";
    for (const DriveEntry &entry : files)
        if (!entry.folder && lowered(entry.name) == wanted) return &entry;
    return nullptr;
}

std::vector<TransliteOption> libraryToppersFor(
    const std::vector<DriveEntry> &files, std::wstring_view gameId) {
    return libraryOptionsFor(files, gameId, &isTopperLibraryMedia);
}

std::vector<TransliteOption> allLibraryToppers(
    const std::vector<DriveEntry> &files) {
    return allLibraryOptions(files, &isTopperLibraryMedia);
}

std::vector<TransliteOption> searchLibraryToppers(
    const std::vector<DriveEntry> &files, std::wstring_view keywords) {
    return searchLibraryOptions(files, keywords, &isTopperLibraryMedia);
}

std::wstring topperLibraryInstallName(std::wstring_view tableStem,
                                      std::wstring_view mediaFileName) {
    const std::wstring extension = extensionOf(mediaFileName);
    return std::wstring(tableStem) +
           (isTopperLibraryVideo(mediaFileName) ? L".topper." : L".topper-image.") +
           extension;
}

}  // namespace kiki::native::backglass
