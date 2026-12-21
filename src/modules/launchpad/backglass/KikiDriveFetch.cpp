#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "KikiDriveFetch.h"

#include "modules/download_accounts/GoogleDriveFiles.h"
#include "platform/windows/CentralDataRoot.h"

#include <windows.h>

#include <atomic>

namespace kiki::native::backglass {
namespace {

const wchar_t kSignInNeeded[] =
    L"Sign in through Options > Shared Library, "
    L"then click Retry Kiki artwork.";
const wchar_t kNotConfigured[] =
    L"Shared Library is not configured for this build.";

}  // namespace

bool listKikiDriveFolder(const std::wstring &folderId,
                         std::vector<DriveEntry> *entries,
                         std::wstring *error, bool *needsSignIn) {
    if (!*google_drive::kGatewayUrl) {
        *error = kNotConfigured;
        return false;
    }
    google_drive::Session account(centralDataRoot());
    if (!account.account().signedIn) {
        /* The shared Drive left link-sharing on 2026-09-11; without the
         * gateway there is no listing to fall back to. */
        if (needsSignIn) *needsSignIn = true;
        *error = kSignInNeeded;
        return false;
    }
    return google_drive::listGoogleFolder(folderId, entries, error);
}

bool fetchKikiDriveFile(const std::wstring &fileId,
                        const std::wstring &destination,
                        std::uint64_t byteLimit, std::wstring *error,
                        const DownloadProgress &progress) {
    if (progress && !progress(0)) { *error = L"Cancelled."; return false; }
    if (!*google_drive::kGatewayUrl) { *error = kNotConfigured; return false; }
    google_drive::Session account(centralDataRoot());
    if (!account.account().signedIn) { *error = kSignInNeeded; return false; }
    std::uint64_t bytes = 0;
    if (!google_drive::googleFileSize(fileId, &bytes, error)) return false;
    if (bytes > byteLimit) {
        *error = L"The file exceeds the " +
                 std::to_wstring(byteLimit / (1024 * 1024)) +
                 L" MiB download limit.";
        return false;
    }
    if (progress && !progress(0)) { *error = L"Cancelled."; return false; }
    ResumableDownloadResult outcome;
    return google_drive::downloadGoogleFile(fileId, destination, bytes,
                                            &outcome, error, progress);
}

std::wstring kikiDriveTempPath(const std::wstring &suffix) {
    wchar_t buffer[MAX_PATH]{};
    const DWORD length = GetTempPathW(MAX_PATH, buffer);
    if (!length || length >= MAX_PATH) return {};
    static std::atomic<unsigned> counter{0};
    return std::wstring(buffer) + L"kiki-translite-" +
           std::to_wstring(GetCurrentProcessId()) + L"-" +
           std::to_wstring(counter.fetch_add(1)) + suffix;
}

void removeKikiDriveTemp(const std::wstring &path) {
    if (path.empty()) return;
    DeleteFileW(path.c_str());
    // Resumable downloads retain this on failure; these unique paths are not reused.
    DeleteFileW((path + L".part").c_str());
}

}  // namespace kiki::native::backglass
