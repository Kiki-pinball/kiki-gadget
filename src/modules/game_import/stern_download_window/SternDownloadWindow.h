#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "platform/windows/PortableEnvironment.h"

#include <functional>
#include <string>
#include <vector>
#include <utility>

/* The ROM download tool lists images and ROM sets against the
 * installed runtime inventory, verifies downloads, and hands archives to
 * the app for import. Verified accounts can use Google Drive; the source
 * checkbox is local to the window. Conversion requests select their source
 * and restrict the catalog to the installed release. An active transfer keeps
 * its original recipient even if another request opens the window. */
namespace kiki::native::stern_download_window {

inline constexpr wchar_t kWindowTitle[] = L"Download ROMs";

struct SternDownloadContext {
    std::wstring launchpadPalette = L"purple";
    /* Optional: lets the window remember its placement between runs. */
    const PortablePaths *paths = nullptr;
    /* The runtime DLL whose machine-profile inventory decides which catalog
     * versions will run. */
    std::wstring runtimeLibraryPath;
    /* Downloads land in <libraryRoot>\downloads; the app resolves the root. */
    std::wstring libraryRoot;
    // Identity-only library snapshot: game ID/directory and exact release.
    std::vector<std::wstring> installedProfiles;
    std::function<bool(const std::wstring &)> onInstalledGame;
    // Optional conversion request: show only this exact installed release.
    std::wstring matchingGameDirectory;
    std::wstring matchingVersion;
    // A card update keeps every version of one title, independent of conversion.
    std::wstring updateGameId;
    bool preferKikiDrive = true;
    /* Receives one-line status text for the launchpad. May be empty. */
    std::function<void(const std::wstring &)> reportStatus;
    /* Called on the UI thread once a verified download (or a file that was
     * already downloaded) is ready to import. False keeps a conversion request
     * available to retry without downloading the file again. */
    std::function<bool(const std::wstring &archive,
                       const std::wstring &displayName,
                       const std::wstring &landingLeaf)>
        onArchiveReady;
};

void showSternDownloadWindow(HWND owner, HINSTANCE instance,
                             const SternDownloadContext &context);

/* Whether a transfer is running; the app refuses to start an installation or
 * close while it is. */
bool sternDownloadInProgress();
// Clear account-specific offers immediately when Options changes identity.
void refreshSharedDownloads();

/* Cancels a running transfer (its .part stays for a later resume), joins
 * the worker, and closes the window. Called from the app's shutdown path. */
void cancelSternDownloadForShutdown();

}  // namespace kiki::native::stern_download_window
