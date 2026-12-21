#pragma once

#include "../zip/Zip.h"

namespace kiki::native::rar {

// Set once at startup. Tests use an isolated data root.
void configure(const std::wstring &dataRoot);
bool needsTool(const std::wstring &path);
bool installTool(std::wstring *error);
inline constexpr auto downloadQuestion =
    L"Download the free UnRAR tool from RARLAB to open this archive?\r\n\r\n"
    L"Gadget will save it in KikiData for offline use. You can also extract the file yourself.";

bool inspectArchive(const std::wstring &path,
                    std::vector<zip::ArchiveMember> *members,
                    std::wstring *error);

// Only the caller's new output file is written. Archive paths and links are
// never materialized. The selected payload must pass UnRAR's checksum check.
bool extractNamedMember(const std::wstring &path, const std::string &name,
                        const std::wstring &outputPath, std::wstring *error);

}  // namespace kiki::native::rar
