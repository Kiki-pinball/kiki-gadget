#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "platform/windows/PortableEnvironment.h"
#include "DriveFolderListing.h"

#include <functional>
#include <string>

/* The "Tables on Kiki's Google Drive" tool: reads the Kiki project's shared
 * Drive folder live, finds the folder for the selected game, lists the
 * tables kept there with their companion files, and downloads one into the
 * game's folder. One window exists at a time; showing it for another game
 * retargets the open window. */
namespace kiki::native::drive_tables {

struct DriveTablesContext {
    SharedGameFolders initialFolders;
    std::wstring gameDisplayName;  // shown above the folder choice
    /* The selected game in Stern's terms, used to pick its Drive folder.
     * Any of these may be empty or zero. */
    std::wstring title;
    std::wstring edition;
    int year = 0;
    std::wstring gameId;
    /* Where downloaded files land, under the names Drive shows. */
    std::wstring tableDirectory;
    /* The game's current .vpx, so its row reads "Current". May be empty. */
    std::wstring currentTableFile;
    std::wstring launchpadPalette = L"purple";
    /* Optional: lets the window remember its placement between runs. */
    const PortablePaths *paths = nullptr;
    SessionLog *log = nullptr;
    /* Receives one-line status text for the launchpad. May be empty. */
    std::function<void(const std::wstring &)> reportStatus;
    /* Called on the UI thread with the full path of the table to use, after
     * a download completed or when the user chose an installed copy. */
    std::function<bool(const std::wstring &installedTablePath)> onTableInstalled;
    // Returns to the installed game's card without automatically launching it.
    std::function<void(const std::wstring &installedTablePath)> onContinue;
};

void showDriveTablesWindow(HWND owner, HINSTANCE instance,
                           const DriveTablesContext &context);

bool driveTableDownloadActive();
void closeDriveTablesWindow();

}  // namespace kiki::native::drive_tables
