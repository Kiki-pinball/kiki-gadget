#pragma once

#include <cstddef>
#include <string_view>
#include "GoogleDriveEntry.h"
#include "modules/download_accounts/GoogleDriveAccount.h"
#include "modules/updates/download/Download.h"
namespace kiki::native::google_drive {
bool parseApiFiles(const json::Value &document, std::vector<DriveEntry> *entries,
                    std::string *nextPage, std::wstring *error, size_t *skipped = nullptr);
std::wstring windowsFileName(std::wstring_view name);
std::wstring localFileName(const DriveEntry &entry);
bool listGoogleFolder(const std::wstring &id, std::vector<DriveEntry> *entries,
                       std::wstring *error, const google_drive::Log &log = {});
bool googleFileSize(const std::wstring &id, std::uint64_t *bytes,
                     std::wstring *error, const google_drive::Log &log = {});
// Use the same account session that granted the package.
bool downloadSystemArchive(Session &session, const std::wstring &id, const std::wstring &destination,
                           std::uint64_t expectedBytes, const std::string &expectedSha256,
                           std::wstring *error, const DownloadProgress &progress);
bool downloadVerifiedGoogleFile(const std::wstring &id, const std::wstring &destination,
                                 std::uint64_t expectedBytes, const std::string &expectedSha256,
                                 std::wstring *error, const DownloadProgress &progress = {},
                                 const google_drive::Log &log = {});
// Only a personalized ROM set uses the receipt-aware source digest.
bool downloadVerifiedGoogleRomSet(const std::wstring &id, const std::wstring &destination,
                                  std::uint64_t expectedBytes, const std::string &expectedSha256,
                                  std::wstring *error, const DownloadProgress &progress,
                                  const DownloadDigest &memberSourceDigest,
                                  const google_drive::Log &log = {});
bool downloadGoogleFile(const std::wstring &id, const std::wstring &destination,
                         std::uint64_t expectedBytes, ResumableDownloadResult *result,
                         std::wstring *error, const DownloadProgress &progress,
                         const google_drive::Log &log = {});
}
