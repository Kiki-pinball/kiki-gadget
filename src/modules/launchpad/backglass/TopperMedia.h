#pragma once

#include <string>
#include "MediaInstallation.h"

namespace kiki::native::backglass::topper_media {

enum class Kind { Video, Image };

// The catalog row and fetched asset can differ (a forum page may offer a pack).
// Drive rows use a stable "drive:<file id>" identity, never their display name.
using media_installation::Source;
using media_installation::Installed;
struct Inventory {
    Installed video, image;
    const Installed &get(Kind kind) const { return kind == Kind::Video ? video : image; }
    bool any() const { return !video.path.empty() || !image.path.empty(); }
};
Inventory inventory(const std::wstring &table);
Source source(const std::wstring &table, Kind kind);
bool recordSource(const std::wstring &table, Kind kind, const Source &source,
                  std::wstring *error = nullptr);
using media_installation::driveRow;

using media_installation::Action;
Action actionFor(const Inventory &installed, Kind kind, const std::wstring &row);
// Spreadsheet rows do not declare their media type before downloading.
inline Kind catalogKind(const Inventory &installed, const std::wstring &row) {
    return installed.image.matches(row) && !installed.video.matches(row)
        ? Kind::Image : Kind::Video;
}
const wchar_t *actionLabel(Action action);
inline constexpr auto kInstalledLabel = media_installation::installedLabel;
std::wstring removalQuestion(const std::wstring &table, const std::wstring &label);

const wchar_t *setting(Kind kind);
const wchar_t *suffix(Kind kind);

// Media filenames, references and placement settings follow the effective INI.
// Existing table overrides win; folderNamed chooses the destination when
// there is no INI yet. A folder INI's media is shared by its table versions.
std::wstring iniPath(const std::wstring &table, bool folderNamed = false);
std::wstring destination(const std::wstring &table, Kind kind,
                         const std::wstring &extension, bool folderNamed = false);
std::wstring existing(const std::wstring &table, Kind kind);
std::wstring replacementPath(const std::wstring &table, Kind kind,
                             const std::wstring &extension, bool folderNamed);
std::wstring scopeDescription(const std::wstring &table, bool folderNamed = false);

// The caller validates the media format and obtains replacement consent.
bool install(const std::wstring &source, const std::wstring &table, Kind kind,
             const std::wstring &extension, bool folderNamed,
             std::wstring *installedPath, std::wstring *error, const Source &origin = {});
// Remove the INI reference. Keep external files and files another INI still uses.
bool remove(const std::wstring &table, Kind kind, std::wstring *error);

}  // namespace kiki::native::backglass::topper_media
