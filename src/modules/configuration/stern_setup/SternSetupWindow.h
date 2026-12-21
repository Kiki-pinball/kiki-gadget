#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <string>

namespace kiki::native::stern {

enum class SetupDecision { Cancel, CatalogName };
enum class SetupSource { Archive, ExtractedRom };

// The initial suggestion is <parentDirectory>\<catalog folder name>.
// The editable field and native Browse picker both select the exact table
// folder. The result is returned through destinationTableDirectory.
struct DestinationOffer {
    std::wstring parentDirectory;
    std::wstring landingLeaf;
    std::wstring (*chooseTableDirectory)(
        HWND owner, const std::wstring &currentTableDirectory) = nullptr;
    std::wstring imagesParent;
    // Independent native packages are the only folder-based installs.
    bool romSet = true;
};

SetupDecision showTableSetupWindow(
    HWND owner, const std::wstring &detectedName, SetupSource source,
    std::wstring *folderName,
    const DestinationOffer *destination = nullptr,
    std::wstring *destinationTableDirectory = nullptr);

}  // namespace kiki::native::stern
