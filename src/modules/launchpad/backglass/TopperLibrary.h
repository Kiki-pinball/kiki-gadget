#pragma once

#include "TransliteLibrary.h"

/* The "_Topper" folder on Kiki's Google Drive: topper artwork named
 * "<family>__<variant>.<ext>" exactly like the translite library, listed
 * with the family and edition rules shared from TransliteLibrary. What is
 * specific here is which files count as media:
 *
 *  - images (png/jpg/webp) install beside the table as
 *    `<table stem>.topper-image.<ext>` for the plugin's TopperImage;
 *  - videos (mp4/m4v/mov) go through the existing topper video installer;
 *  - a media file may bring a companion "<family>__<variant>.ini" whose
 *    [Plugin.Kiki] screen placement travels with the image. The companion
 *    is never a row of its own; it is fetched alongside its image.
 *
 * Everything here is pure: no window, no network. */
namespace kiki::native::backglass {

inline constexpr std::wstring_view kTopperFolderName = L"_Topper";

std::vector<TransliteOption> kikiTopperChoices(
    const std::vector<DriveEntry> &files, std::wstring_view gameId, bool builtIn);

/* The id of "_Topper" among the Kiki root's children, or empty. */
std::wstring topperFolderId(const std::vector<DriveEntry> &rootEntries);

/* Which library file names are listed, and which install path each takes. */
bool isTopperLibraryImage(std::wstring_view fileName);
bool isTopperLibraryVideo(std::wstring_view fileName);
bool isTopperLibraryMedia(std::wstring_view fileName);

/* The companion settings file a media row may bring: the same stem with an
 * .ini extension. Returns the listing's entry or null. */
const DriveEntry *topperCompanionFor(const std::vector<DriveEntry> &files,
                                     std::wstring_view mediaFileName);

/* The game's family, edition-matched first -- the translite rules applied
 * to the topper media set. */
std::vector<TransliteOption> libraryToppersFor(
    const std::vector<DriveEntry> &files, std::wstring_view gameId);
std::vector<TransliteOption> allLibraryToppers(
    const std::vector<DriveEntry> &files);
/* The media rows a typed search finds, by the translite search rule. */
std::vector<TransliteOption> searchLibraryToppers(
    const std::vector<DriveEntry> &files, std::wstring_view keywords);

/* The file name a library row will install as beside the table:
 * `<stem>.topper.<ext>` for a video, `<stem>.topper-image.<ext>` for an
 * image. For messages that tell the user what to expect. */
std::wstring topperLibraryInstallName(std::wstring_view tableStem,
                                      std::wstring_view mediaFileName);

}  // namespace kiki::native::backglass
