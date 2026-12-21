#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace kiki::native {

using DownloadProgress = std::function<bool(std::uint64_t)>;
using DownloadResponseError = std::function<std::wstring(unsigned, std::string_view)>;
using DownloadVerificationStarted = std::function<void()>;
// Personalized ZIPs retain the source bytes in disjoint regions. Their
// digest reader also verifies the receipt layout before comparison.
using DownloadDigest = std::function<bool(const std::wstring &, std::string *, std::wstring *)>;

// A successful check holds the exact file open for reading through handoff.
// The caller chooses the digest required by the source, never by the file.
enum class DownloadChecksum { Sha1, Sha256 };
struct VerifiedLocalDownload;
std::shared_ptr<const VerifiedLocalDownload> verifyLocalDownload(
    const std::wstring &path, std::uint64_t expectedBytes, DownloadChecksum kind,
    const std::string &expectedDigest, const std::atomic<bool> &cancel, std::wstring *error);

bool sha1File(const std::wstring &path, std::string *digest, std::wstring *error = nullptr);
// A table can be edited or replaced during discovery. The caller checks its
// file revision before using the result. Downloads still deny writes during verification.
bool sha1TableFile(const std::wstring &path, std::string *digest, const std::atomic<bool> &cancel);

bool downloadHttpsBytes(const std::wstring &url, std::uint64_t maximumBytes,
                        std::string *bytes, std::wstring *error);
bool downloadFile(const std::wstring &url, const std::wstring &destination,
                  std::uint64_t maximumBytes, std::uint64_t *downloadedBytes,
                  std::wstring *error,
                  const DownloadProgress &progress = {});
bool downloadVerifiedFile(const std::wstring &url,
                          const std::wstring &destination,
                          std::uint64_t expectedBytes,
                          const std::string &expectedSha256,
                          std::wstring *error,
                          const DownloadProgress &progress = {},
                          const DownloadVerificationStarted &
                              verificationStarted = {},
                          const std::vector<std::wstring> &originHeaders = {},
                          const DownloadResponseError &responseError = {});

// Keep the whole-file entry point above compatible with independent installers.
bool downloadVerifiedFileWithDigest(
    const std::wstring &url, const std::wstring &destination, std::uint64_t expectedBytes,
    const std::string &expectedSha256, std::wstring *error, const DownloadProgress &progress,
    const DownloadVerificationStarted &verificationStarted,
    const std::vector<std::wstring> &originHeaders, const DownloadResponseError &responseError,
    const DownloadDigest &sourceDigest);

struct ResumableDownloadResult {
    std::uint64_t bytes = 0;
    std::string sha1Hex;  // lowercase SHA-1 of the completed file
};

/* Downloads a large file through `destination + L".part"` and resumes an
 * earlier partial file with an HTTP Range request. `expectedBytes` (when
 * nonzero) must match the server's total; `expectedSha1Hex` (when not empty)
 * must match the whole-file SHA-1, otherwise the server's own
 * x-bz-info-large_file_sha1 header is used when it is present. A cancelled
 * or interrupted download keeps the .part so a later call resumes; a hash
 * mismatch deletes it. `progress` receives the total bytes on disk so far and
 * returns false to cancel. The optional token also interrupts hashing of a
 * complete partial file, even when no network transfer was needed. */
bool downloadResumableFile(const std::wstring &url,
                           const std::wstring &destination,
                           std::uint64_t expectedBytes,
                           const std::string &expectedSha1Hex,
                           ResumableDownloadResult *result,
                           std::wstring *error,
                           const DownloadProgress &progress = {},
                           const std::vector<std::wstring> &originHeaders = {},
                           const DownloadResponseError &responseError = {},
                           const std::atomic<bool> *cancel = nullptr);

}  // namespace kiki::native
