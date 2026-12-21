#pragma once

#include <string>
#include <vector>
#include "MediaInstallation.h"

/* Puts a directB2S backglass beside a VPX table and turns on the built-in
 * B2S plugin for that table. Everything here works on paths only; the
 * window decides when to ask the user about overwrites and archive choices. */
namespace kiki::native::backglass {

// Content signatures take precedence over a server-provided filename.
std::wstring backglassDownloadExtension(const std::string &leadingBytes,
                                         const std::wstring &serverFileName);

// Existing table-specific files take priority over the shared folder fallback.
std::wstring backglassPathFor(const std::wstring &tablePath, bool folderNamed = false);
std::wstring sidecarIniPathFor(const std::wstring &tablePath);

bool backglassInstalled(const std::wstring &tablePath,
                        std::wstring *installedPath = nullptr);
media_installation::Installed installedBackglassMedia(const std::wstring &tablePath);
bool recordBackglassSource(const std::wstring &tablePath, const std::wstring &installedPath,
                          const media_installation::Source &source, std::wstring *error);

/* Members of an archive that are directB2S files, in archive order. */
bool listBackglassMembers(const std::wstring &archivePath,
                          std::vector<std::string> *members,
                          std::wstring *error);

struct InstallOptions {
    /* Replace an existing backglass. Off by default so a click never
     * silently destroys a hand-picked file. */
    bool overwrite = false;
    // Use folder names for new files; existing effective files take priority.
    bool folderNamed = false;
    /* Which member to take from an archive with several backglasses; empty
     * means "the only one". */
    std::string archiveMember;
    media_installation::Source source;
};

enum class InstallOutcome {
    Installed,
    /* A backglass already exists and overwrite was off. */
    DestinationExists,
    /* The archive has several backglasses; memberChoices lists them. */
    ChooseMember,
    Failed,
};

/* Installs from a .directb2s or a .zip or .rar containing one. Copies through a
 * temporary file so an interrupted copy never leaves a half-written
 * backglass, then enables [Plugin.B2S] Enable=1 in the table's sidecar INI,
 * creating the INI when the table has none. */
InstallOutcome installBackglass(const std::wstring &sourcePath,
                                const std::wstring &tablePath,
                                const InstallOptions &options,
                                std::wstring *installedPath,
                                std::vector<std::string> *memberChoices,
                                std::wstring *error);

bool enableB2sPlugin(const std::wstring &tablePath, std::wstring *error, bool folderNamed = false);
bool removeBackglass(const std::wstring &tablePath, std::wstring *error);

/* Whether the bytes look like a directB2S document. Exposed so the window
 * can reject an HTML error page that a site served under a file name. */
bool looksLikeDirectB2s(const std::string &leadingBytes);

}  // namespace kiki::native::backglass
