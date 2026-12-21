#pragma once

#include "../zip/Zip.h"

namespace kiki::native::sevenzip {

/* Lists the members of a 7z archive the way the ZIP and RAR readers do, so
 * the backglass installer can offer the same member chooser. Links are not
 * listed; directories are flagged. */
bool inspectArchive(const std::wstring &path,
                    std::vector<zip::ArchiveMember> *members,
                    std::wstring *error);

/* Decodes one member into a new output file the caller names. Archive paths
 * and links are never materialized, encrypted and unsupported coders are
 * refused, and the decoder's CRC check must pass before the file is kept. */
bool extractNamedMember(const std::wstring &path, const std::string &name,
                        const std::wstring &outputPath, std::wstring *error);

}  // namespace kiki::native::sevenzip
