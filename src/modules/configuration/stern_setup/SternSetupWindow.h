#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <functional>
#include <string>

namespace kiki::native::stern {

using SetupAccepted = std::function<void(std::wstring name, std::wstring directory)>;
enum class SetupSource { Archive, ExtractedRom };

// The initial suggestion is <parentDirectory>\<catalog folder name>.
// The editable field and native Browse picker both select the exact table
// folder. The result is returned on acceptance.
struct DestinationOffer {
    std::wstring parentDirectory;
    std::wstring landingLeaf;
    std::wstring (*chooseTableDirectory)(
        HWND owner, const std::wstring &currentTableDirectory) = nullptr;
    std::wstring imagesParent;
    // Independent native packages are the only folder-based installs.
    bool romSet = true;
    bool spike2 = false;
    std::wstring sourcePath;
};

void showTableSetupWindow(HWND owner, const std::wstring &detectedName,
                          SetupSource source, SetupAccepted accepted,
                          const DestinationOffer *destination = nullptr);
bool translateTableSetupMessage(MSG *message);

}  // namespace kiki::native::stern
