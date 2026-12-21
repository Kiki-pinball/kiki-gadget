#pragma once

#include "modules/download_accounts/GoogleDriveEntry.h"
#include "modules/updates/download/Download.h"

#include <string>
#include <vector>

/* How the Backglass tool reads Kiki's shared Google Drive, for both the
 * "_Backglass" translite library and the "_Topper" library. Reading the
 * Drive follows the Drive Tables window exactly, so a user meets one set of
 * rules rather than two: everything goes through the Shared Library file
 * service, and signed-out use asks for the Google sign-in (the shared Drive
 * left link-sharing on 2026-09-11, so there is no public page to read).
 * Extracted from TransliteSource.cpp so the topper source shares the fetch
 * paths. */
namespace kiki::native::backglass {

using DriveEntry = google_drive::DriveEntry;

/* A translite or topper image is a few megabytes; this only has to stop a
 * runaway. */
inline constexpr std::uint64_t kDriveArtworkByteLimit = 64ULL * 1024 * 1024;
/* A topper video is bigger than artwork but still bounded. */
inline constexpr std::uint64_t kDriveVideoByteLimit = 512ULL * 1024 * 1024;
/* A companion INI is a handful of lines. */
inline constexpr std::uint64_t kDriveCompanionByteLimit = 1024 * 1024;

/* One listing step. Returns false with error set; signed out, `needsSignIn`
 * says a Google sign-in is what gets a listing. */
bool listKikiDriveFolder(const std::wstring &folderId,
                         std::vector<DriveEntry> *entries,
                         std::wstring *error, bool *needsSignIn);

/* Fetches one Drive file through the gateway, refusing files over
 * `byteLimit`; signed out it fails with the sign-in guidance. */
bool fetchKikiDriveFile(const std::wstring &fileId,
                        const std::wstring &destination,
                        std::uint64_t byteLimit, std::wstring *error,
                        const DownloadProgress &progress);

/* A unique per-process temporary path for a fetched file, or empty when
 * Windows will not provide a temporary folder. */
std::wstring kikiDriveTempPath(const std::wstring &suffix);

/* Removes a fetched temporary and the .part a resumable download may have
 * retained beside it. */
void removeKikiDriveTemp(const std::wstring &path);

}  // namespace kiki::native::backglass
