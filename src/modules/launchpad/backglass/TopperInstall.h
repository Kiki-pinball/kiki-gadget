#pragma once

#include "TopperMedia.h"

#include <string>
#include <string_view>

/* Puts topper media beside a VPX table and points the table's sidecar INI
 * at it: a video as `<INI stem>.topper.<ext>` behind `[Plugin.Kiki]
 * TopperVideo=`, an image as `<INI stem>.topper-image.<ext>` behind
 * `TopperImage=`. The separately shipped Kiki VPX plugin decodes only
 * non-fragmented MP4/MOV carrying an H.264 (avc1/avc3) track, so video
 * installation validates the container up front. The UI offers Windows
 * conversion when the original is incompatible. Everything here works on paths only, like
 * BackglassInstall. The effective INI can be table-named or folder-named;
 * existing table overrides take precedence. */
namespace kiki::native::backglass {

/* `<INI stem>.topper.<extension>` beside the table; the extension is
 * passed without a leading dot, for example L"mp4". */
std::wstring topperVideoPathFor(const std::wstring &tablePath,
                                const std::wstring &extension, bool folderNamed = false);

/* Resolves TopperVideo from the effective INI, including legacy file names. */
bool topperInstalled(const std::wstring &tablePath,
                     std::wstring *installedPath = nullptr);

/* The extension (without dot) a finished download should be saved under.
 * Content signatures recognize PNG, JPEG, WebP and ISO BMFF ("mp4"); an HTML error page,
 * or an archive is refused with an error and an empty return. Other known
 * video containers reach the optional Windows conversion flow. The server file name only breaks a signature-less tie. */
std::wstring topperDownloadExtension(std::string_view leadingBytes,
                                     const std::wstring &serverFileName,
                                     std::wstring *error);

/* A minimal read-only ISO BMFF scan sufficient for install time: the file
 * must parse as top-level boxes, contain no `moof` (fragmented MP4), and
 * carry an avc1/avc3 sample entry inside `moov`. Composition offsets do not
 * determine codec compatibility. Not a demuxer or a playback guarantee. */
bool validateTopperMp4(const std::wstring &path, std::wstring *error);

/* Validates, copies through a temporary name beside the table, renames into
 * place, removes a previously installed topper of a different extension,
 * then writes `[Plugin.Kiki] TopperVideo=<file name>` into the sidecar INI,
 * creating the sidecar when the table has none. */
bool installTopperVideo(const std::wstring &sourceFile,
                        const std::wstring &tablePath,
                        std::wstring *installedPath,
                        std::wstring *error, bool folderNamed = false,
                        const topper_media::Source &origin = {});

/* Removes the effective INI reference and unreferenced managed media,
 * blanking TopperVideo in place along with the
 * remembered download source. */
bool removeTopperVideo(const std::wstring &tablePath, std::wstring *error);

/* Stable source identity in Gadget's own media catalog, bound to the actual
 * installed file and its checksum. Transient URL parameters are discarded.
 * An empty URL clears identity (hand-installed files have no source). */
bool recordTopperVideoSource(const std::wstring &tablePath,
                             const std::wstring &url,
                             std::wstring *error = nullptr);
std::wstring topperVideoSource(const std::wstring &tablePath);

/* `<INI stem>.topper-image.<extension>` beside the table (TopperImageInstall.cpp). */
std::wstring topperImagePathFor(const std::wstring &tablePath,
                                const std::wstring &extension, bool folderNamed = false);

/* Resolves TopperImage from the effective INI, including legacy file names. */
bool topperImageInstalled(const std::wstring &tablePath,
                          std::wstring *installedPath = nullptr);

/* The two placement keys a library companion INI may carry for an image
 * topper. Empty means absent; absent keys are left untouched on install so
 * the plugin's defaults (or the user's own values) survive. */
struct TopperCompanionSettings {
    std::wstring screenRect;      // "TopperScreenRect", e.g. "442,125,115,185"
    std::wstring screenRotation;  // "TopperScreenRotation"; plugin default 90
};

/* Reads ONLY TopperScreenRect and TopperScreenRotation from the
 * [Plugin.Kiki] section of `iniText`. Tolerates a full table INI: other
 * sections and keys are ignored, as are a UTF-8 BOM and CRLF endings. */
TopperCompanionSettings topperCompanionSettings(std::string_view iniText);

/* Copies the image beside the table as `<INI stem>.topper-image.<ext>`
 * (temporary name, then one rename), removes an image of another
 * extension, and writes `[Plugin.Kiki] TopperImage=<file name>` into the
 * sidecar INI, creating the sidecar when the table has none. A non-empty
 * `companionIniText` also applies its TopperScreenRect/TopperScreenRotation
 * values. */
bool installTopperImage(const std::wstring &sourceFile,
                        const std::wstring &tablePath,
                        std::string_view companionIniText,
                        std::wstring *installedPath,
                        std::wstring *error, bool folderNamed = false,
                        const topper_media::Source &origin = {});

// Community downloads are plain artwork, distinct from Drive's screen-composited images.
bool staticTopperImageInstalled(const std::wstring &tablePath);
// A lamp-free layout uses the plugin's existing renderer without a live screen insert.
bool exportStaticTopperImage(const std::wstring &tablePath, const std::wstring &layoutPath,
                            std::wstring *error);

/* Removes the effective INI reference and unreferenced managed media,
 * blanking TopperImage in place, mirroring removeTopperVideo. */
bool removeTopperImage(const std::wstring &tablePath, std::wstring *error);

}  // namespace kiki::native::backglass
