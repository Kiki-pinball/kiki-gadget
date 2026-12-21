#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "Download.h"
#ifdef KIKI_GITHUB_REHEARSAL
#include "GithubRehearsal.h"
#endif

#include "DownloadResume.h"
#include "DownloadResponse.h"
#include "WindowsHttpRequest.h"
#include "../../../core/SignedUpdateContract.h"
#include "../../../platform/windows/PortableEnvironment.h"

#include <windows.h>

#include <bcrypt.h>

#include <array>
#include <limits>
#include <vector>

namespace kiki::native {

namespace {

std::string lowercaseHex(const std::uint8_t *bytes, size_t count) {
    static constexpr char kDigits[] = "0123456789abcdef";
    std::string text;
    text.reserve(count * 2);
    for (size_t index = 0; index < count; ++index) {
        text.push_back(kDigits[bytes[index] >> 4]);
        text.push_back(kDigits[bytes[index] & 0x0f]);
    }
    return text;
}

/* Streams the whole file through CNG SHA-1. Multi-gigabyte images make an
 * in-memory hash impossible, so this mirrors sha256File's chunked shape. */
bool hashSha1File(const std::wstring &path, std::string *hex,
                  std::wstring *error, const std::atomic<bool> *tableCancel = nullptr) {
    const DWORD share = tableCancel ? FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE : FILE_SHARE_READ;
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, share,
                              nullptr, OPEN_EXISTING,
                              FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        download_detail::setError(
            error, L"Cannot open the downloaded file for verification: " +
                       windowsError(GetLastError()));
        return false;
    }
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    NTSTATUS status = BCryptOpenAlgorithmProvider(
        &algorithm, BCRYPT_SHA1_ALGORITHM, nullptr, 0);
    if (status >= 0)
        status = BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0);
    std::vector<std::uint8_t> buffer(1024 * 1024);
    bool readFailed = false;
    while (status >= 0 && !(tableCancel && tableCancel->load())) {
        DWORD read = 0;
        if (!ReadFile(file, buffer.data(), static_cast<DWORD>(buffer.size()),
                      &read, nullptr)) {
            readFailed = true;
            break;
        }
        if (!read) break;
        status = BCryptHashData(hash, buffer.data(), read, 0);
    }
    std::array<std::uint8_t, 20> digest{};
    if (status >= 0 && !readFailed)
        status = BCryptFinishHash(hash, digest.data(),
                                  static_cast<ULONG>(digest.size()), 0);
    if (hash) BCryptDestroyHash(hash);
    if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
    CloseHandle(file);
    if (tableCancel && tableCancel->load()) return false;
    if (readFailed) {
        download_detail::setError(
            error, L"Cannot read the downloaded file for verification.");
        return false;
    }
    if (status < 0) {
        download_detail::setError(
            error, L"Windows could not calculate the download's SHA-1.");
        return false;
    }
    *hex = lowercaseHex(digest.data(), digest.size());
    return true;
}

bool fileSize(HANDLE file, std::uint64_t *size) {
    LARGE_INTEGER value{};
    if (!GetFileSizeEx(file, &value)) return false;
    *size = static_cast<std::uint64_t>(value.QuadPart);
    return true;
}

bool seekTo(HANDLE file, std::uint64_t offset) {
    LARGE_INTEGER position{};
    position.QuadPart = static_cast<LONGLONG>(offset);
    return SetFilePointerEx(file, position, nullptr, FILE_BEGIN);
}

std::wstring bytesText(std::uint64_t bytes) {
    return std::to_wstring(bytes) + L" bytes";
}

}  // namespace

bool sha1File(const std::wstring &path, std::string *digest, std::wstring *error) {
    return hashSha1File(path, digest, error);
}

bool sha1TableFile(const std::wstring &path, std::string *digest, const std::atomic<bool> &cancel) {
    return hashSha1File(path, digest, nullptr, &cancel);
}

bool downloadHttpsBytes(const std::wstring &url, std::uint64_t maximumBytes,
                        std::string *bytes, std::wstring *error) {
    if (!bytes || !maximumBytes ||
        maximumBytes > std::numeric_limits<size_t>::max()) {
        download_detail::setError(error,
                                  L"The in-memory download limit is invalid.");
        return false;
    }
    bytes->clear();
#ifdef KIKI_GITHUB_REHEARSAL
    if (rehearsal::metadataUrl(url))
        return rehearsal::metadata(url,maximumBytes,*bytes,error);
#endif
    download_detail::InternetHandle session, connection, request;
    if (!download_detail::openRequest(url, &session, &connection, &request,
                                      error))
        return false;
    std::array<char, 64 * 1024> buffer{};
    while (true) {
        DWORD read = 0;
        if (!download_detail::readChunk(request.value, &buffer, &read, error))
            return false;
        if (!read) break;
        if (bytes->size() > maximumBytes - read) {
            download_detail::setError(
                error, L"The downloaded response exceeds its size limit.");
            bytes->clear();
            return false;
        }
        bytes->append(buffer.data(), read);
    }
    if (bytes->empty()) {
        download_detail::setError(
            error, L"The download host returned an empty response.");
        return false;
    }
    if (error) error->clear();
    return true;
}

bool downloadVerifiedFile(const std::wstring &url,
                          const std::wstring &destination,
                          std::uint64_t expectedBytes,
                          const std::string &expectedSha256,
                          std::wstring *error,
                          const DownloadProgress &progress,
                          const DownloadVerificationStarted &
                              verificationStarted,
                          const std::vector<std::wstring> &originHeaders,
                          const DownloadResponseError &responseError) {
    return downloadVerifiedFileWithDigest(url, destination, expectedBytes, expectedSha256, error,
        progress, verificationStarted, originHeaders, responseError,
        [](const std::wstring &path, std::string *digest, std::wstring *why) {
            return update::sha256File(path, digest, why);
        });
}

bool downloadVerifiedFileWithDigest(
    const std::wstring &url, const std::wstring &destination, std::uint64_t expectedBytes,
    const std::string &expectedSha256, std::wstring *error, const DownloadProgress &progress,
    const DownloadVerificationStarted &verificationStarted,
    const std::vector<std::wstring> &originHeaders, const DownloadResponseError &responseError,
    const DownloadDigest &sourceDigest) {
    if (error) error->clear();
    if (!sourceDigest || !expectedBytes || expectedSha256.size() != 64 ||
        regularFile(destination)) {
        download_detail::setError(
            error,
            L"The prepared update destination is invalid or already exists.");
        return false;
    }
    const auto finish = [&](bool ok, std::uint64_t total) {
        if (ok && total != expectedBytes) {
            download_detail::setError(
                error,
                download_detail::downloadSizeError(expectedBytes, total, true));
            ok = false;
        }
        if (ok && verificationStarted) verificationStarted();
        std::string digest;
        if (ok && (!sourceDigest(destination, &digest, error) || digest != expectedSha256)) {
            if (error && error->empty())
                *error =
                    L"The downloaded file checksum does not match the expected SHA-256. The file may have changed or been corrupted; it was not saved.";
            ok = false;
        }
        if (!ok) DeleteFileW(destination.c_str());
        return ok;
    };
#ifdef KIKI_GITHUB_REHEARSAL
    if (originHeaders.empty() && rehearsal::assetUrl(url)) {
        if (!rehearsal::asset(url,destination,expectedBytes,expectedSha256,progress,error)) return false;
        WIN32_FILE_ATTRIBUTE_DATA file{};
        if (!GetFileAttributesExW(destination.c_str(),GetFileExInfoStandard,&file)) return finish(false,0);
        return finish(true,(uint64_t(file.nFileSizeHigh)<<32) | file.nFileSizeLow);
    }
#endif
    download_detail::InternetHandle session, connection, request;
    download_detail::HttpExchange options;
    options.originHeaders = originHeaders;
    options.followRedirects = originHeaders.empty();
    options.manageCookiesManually = !originHeaders.empty();
    options.acceptAnyStatus = true;
    download_detail::HttpResponse response;
    if (!download_detail::exchange(url, options, &session, &connection, &request,
                                   &response, error)) return false;
    const auto responseFailure = download_detail::downloadResponseError(response.status, response.contentType);
    if (!responseFailure.empty()) {
        std::string body;
        if (responseError && response.status != 200) {
            download_detail::readBody(request.value, 64 * 1024, &body, nullptr);
            download_detail::setError(error, responseError(response.status, body));
        } else download_detail::setError(error, responseFailure);
        return false;
    }
    HANDLE file = CreateFileW(destination.c_str(), GENERIC_WRITE, 0, nullptr,
                              CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        download_detail::setError(
            error, L"Cannot create the prepared update file: " +
                       windowsError(GetLastError()));
        return false;
    }
    bool ok = true;
    std::uint64_t total = 0;
    std::array<char, 64 * 1024> buffer{};
    while (ok) {
        DWORD read = 0;
        ok = download_detail::readChunk(request.value, &buffer, &read, error);
        if (!ok || !read) break;
        if (total == 0) {
            const auto failure = download_detail::downloadResponseError(
                response.status, response.contentType, std::string_view(buffer.data(), read));
            if (!failure.empty()) { download_detail::setError(error, failure); ok = false; break; }
        }
        if (total > expectedBytes || read > expectedBytes - total) {
            download_detail::setError(
                error, download_detail::downloadSizeError(expectedBytes, total + read, false));
            ok = false;
            break;
        }
        DWORD written = 0;
        if (!WriteFile(file, buffer.data(), read, &written, nullptr) ||
            written != read) {
            download_detail::setError(
                error, L"Cannot write the prepared update payload: " +
                           windowsError(GetLastError()));
            ok = false;
            break;
        }
        total += read;
        if (progress && !progress(total)) {
            download_detail::setError(
                error, L"The update payload download was cancelled.");
            ok = false;
            break;
        }
    }
    FlushFileBuffers(file);
    CloseHandle(file);
    return finish(ok,total);
}

bool downloadFile(const std::wstring &url, const std::wstring &destination,
                  std::uint64_t maximumBytes, std::uint64_t *downloadedBytes,
                  std::wstring *error, const DownloadProgress &progress) {
    if (destination.empty() || !maximumBytes || regularFile(destination)) {
        download_detail::setError(
            error,
            L"The prepared download destination is invalid or already exists.");
        return false;
    }
    if (downloadedBytes) *downloadedBytes = 0;
    download_detail::InternetHandle session, connection, request;
    if (!download_detail::openRequest(url, &session, &connection, &request,
                                      error))
        return false;
    HANDLE file = CreateFileW(destination.c_str(), GENERIC_WRITE, 0, nullptr,
                              CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        download_detail::setError(
            error, L"Cannot create the downloaded package: " +
                       windowsError(GetLastError()));
        return false;
    }
    bool ok = true;
    std::uint64_t total = 0;
    std::array<char, 64 * 1024> buffer{};
    while (ok) {
        DWORD read = 0;
        ok = download_detail::readChunk(request.value, &buffer, &read, error);
        if (!ok || !read) break;
        if (total > maximumBytes || read > maximumBytes - total) {
            download_detail::setError(
                error, L"The downloaded package exceeds its safety limit.");
            ok = false;
            break;
        }
        DWORD written = 0;
        if (!WriteFile(file, buffer.data(), read, &written, nullptr) ||
            written != read) {
            download_detail::setError(
                error, L"Cannot write the downloaded package: " +
                           windowsError(GetLastError()));
            ok = false;
            break;
        }
        total += read;
        if (progress && !progress(total)) {
            download_detail::setError(error,
                                      L"The package download was cancelled.");
            ok = false;
            break;
        }
    }
    if (ok && (!total || !FlushFileBuffers(file))) {
        download_detail::setError(
            error, !total ? L"The download host returned an empty package."
                          : L"Windows could not flush the downloaded package.");
        ok = false;
    }
    CloseHandle(file);
    if (!ok) DeleteFileW(destination.c_str());
    if (ok && downloadedBytes) *downloadedBytes = total;
    if (ok && error) error->clear();
    return ok;
}

bool downloadResumableFile(const std::wstring &url,
                           const std::wstring &destination,
                           std::uint64_t expectedBytes,
                           const std::string &expectedSha1Hex,
                           ResumableDownloadResult *result,
                           std::wstring *error,
                           const DownloadProgress &progress,
                           const std::vector<std::wstring> &originHeaders,
                           const DownloadResponseError &responseError) {
    using download_detail::ContentRange;
    using download_detail::ResumeDecision;
    if (result) *result = {};
    if (destination.empty()) {
        download_detail::setError(
            error, L"The download destination is empty.");
        return false;
    }
    if (regularFile(destination)) {
        download_detail::setError(
            error, L"The download destination already exists: " +
                       destination +
                       L". Delete or move it before downloading again.");
        return false;
    }
    if (!expectedSha1Hex.empty() && expectedSha1Hex.size() != 40) {
        download_detail::setError(
            error, L"The expected SHA-1 is not 40 hex characters.");
        return false;
    }
    const std::wstring partPath = destination + L".part";

    /* The .part stays open for the whole transfer; its current size is what
     * we ask the server to continue after. */
    HANDLE file = CreateFileW(partPath.c_str(), GENERIC_WRITE, 0, nullptr,
                              OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        download_detail::setError(
            error, L"Cannot open the partial download file: " +
                       windowsError(GetLastError()));
        return false;
    }
    std::uint64_t partSize = 0;
    if (!fileSize(file, &partSize)) {
        CloseHandle(file);
        download_detail::setError(
            error, L"Cannot measure the partial download file: " +
                       windowsError(GetLastError()));
        return false;
    }

    /* A partial file at least as large as the whole image cannot be resumed
     * (the server would answer 416). Equal size goes straight to
     * verification; larger is stale and restarts. */
    std::uint64_t knownTotal = expectedBytes;
    if (partSize && !knownTotal) {
        download_detail::ResourceInfo probe;
        if (download_detail::probeResource(url, &probe, nullptr))
            knownTotal = probe.contentLength;
    }
    bool restart = knownTotal && partSize > knownTotal;
    const bool alreadyComplete = knownTotal && partSize == knownTotal;
    std::uint64_t total = partSize;
    std::uint64_t serverTotal = knownTotal;
    std::string serverSha1Hex;
    bool ok = true;

    if (!alreadyComplete) {
        download_detail::InternetHandle session, connection, request;
        download_detail::HttpResponse response;
        std::vector<std::wstring> headers;
        if (partSize && !restart)
            headers.push_back(download_detail::rangeHeaderFrom(partSize));
        const auto open = [&](const std::vector<std::wstring> &rangeHeaders) {
            if (originHeaders.empty()) return download_detail::openRequest(url, rangeHeaders,
                &session, &connection, &request, &response, error);
            download_detail::HttpExchange options;
            options.headers = rangeHeaders; options.originHeaders = originHeaders;
            options.followRedirects = false; options.acceptAnyStatus = true;
            options.manageCookiesManually = true;
            if (!download_detail::exchange(url, options, &session, &connection, &request, &response, error)) return false;
            if (response.status == 200 || (response.status == 206 && !rangeHeaders.empty())) return true;
            std::string body;
            if (responseError) {
                download_detail::readBody(request.value, 64 * 1024, &body, nullptr);
                download_detail::setError(error, responseError(response.status, body));
            } else download_detail::setError(error, L"The authenticated download returned HTTP " + std::to_wstring(response.status) + L".");
            return false;
        };
        ok = open(headers);
        if (ok && !headers.empty()) {
            ContentRange range;
            const bool haveRange = download_detail::parseContentRange(
                response.contentRange, &range) && range.hasRange;
            if (download_detail::decideResume(
                    partSize, response.status, haveRange, range.start) ==
                ResumeDecision::Restart) {
                restart = true;
                /* A plain 200 already carries the whole body; anything else
                 * needs a fresh unranged request. */
                if (response.status != download_detail::kHttpOk)
                    ok = open({});
            } else if (range.hasTotal) {
                serverTotal = range.total;
            }
        }
        if (ok && response.status == download_detail::kHttpOk &&
            response.hasContentLength)
            serverTotal = response.contentLength;
        if (ok) serverSha1Hex = response.sha1Hex;

        if (ok && expectedBytes && serverTotal != expectedBytes) {
            download_detail::setError(
                error, L"The server reports a file of " +
                           bytesText(serverTotal) + L" but " +
                           bytesText(expectedBytes) +
                           L" were expected. The file on the server may have "
                           L"changed; check for an updated download entry.");
            ok = false;
        }

        if (ok && restart) {
            total = 0;
            if (!seekTo(file, 0) || !SetEndOfFile(file)) {
                download_detail::setError(
                    error, L"Cannot reset the partial download file: " +
                               windowsError(GetLastError()));
                ok = false;
            }
        } else if (ok && !seekTo(file, partSize)) {
            download_detail::setError(
                error, L"Cannot continue the partial download file: " +
                           windowsError(GetLastError()));
            ok = false;
        }

        bool keepPart = true;
        std::array<char, 64 * 1024> buffer{};
        while (ok) {
            DWORD read = 0;
            ok = download_detail::readChunk(request.value, &buffer, &read,
                                           error);
            if (!ok) {
                if (error)
                    *error += L" Run the download again to resume from " +
                              bytesText(total) + L".";
                break;
            }
            if (!read) break;
            if (serverTotal && (total > serverTotal ||
                                read > serverTotal - total)) {
                download_detail::setError(
                    error, L"The download sent more data than the announced "
                           L"file size. The partial file was discarded; "
                           L"run the download again.");
                keepPart = false;
                ok = false;
                break;
            }
            DWORD written = 0;
            if (!WriteFile(file, buffer.data(), read, &written, nullptr) ||
                written != read) {
                download_detail::setError(
                    error, L"Cannot write the downloaded file: " +
                               windowsError(GetLastError()));
                ok = false;
                break;
            }
            total += read;
            if (progress && !progress(total)) {
                download_detail::setError(
                    error, L"The download was cancelled. Run it again to "
                           L"resume from " + bytesText(total) + L".");
                ok = false;
                break;
            }
        }
        if (ok && !FlushFileBuffers(file)) {
            download_detail::setError(
                error, L"Windows could not flush the downloaded file: " +
                           windowsError(GetLastError()));
            ok = false;
        }
        if (ok && serverTotal && total != serverTotal) {
            download_detail::setError(
                error, L"The download ended after " + bytesText(total) +
                           L" of " + bytesText(serverTotal) +
                           L". Run it again to resume.");
            ok = false;
        }
        if (ok && !total) {
            download_detail::setError(
                error, L"The download host returned an empty file.");
            keepPart = false;
            ok = false;
        }
        CloseHandle(file);
        if (!ok) {
            if (!keepPart) DeleteFileW(partPath.c_str());
            return false;
        }
    } else {
        CloseHandle(file);
    }

    // A complete .part may have skipped the request that supplied the checksum.
    if (expectedSha1Hex.empty() && serverSha1Hex.empty() && alreadyComplete) {
        download_detail::ResourceInfo probe;
        if (download_detail::probeResource(url, &probe, nullptr))
            serverSha1Hex = probe.sha1Hex;
    }
    const std::string &reference =
        expectedSha1Hex.empty() ? serverSha1Hex : expectedSha1Hex;
    if (reference.empty()) {
        download_detail::setError(error,
            L"Cannot verify the downloaded image. Neither the catalog nor the server "
            L"provided a checksum. The partial file was kept. Retry later.");
        return false;
    }
    std::string digest;
    if (!sha1File(partPath, &digest, error)) return false;
    if (!download_detail::sameHexDigest(digest, reference)) {
        DeleteFileW(partPath.c_str());
        download_detail::setError(
            error, L"The downloaded file failed SHA-1 verification (got " +
                       wide(digest) + L", expected " + wide(reference) +
                       L"). The partial file was removed; run the download "
                       L"again.");
        return false;
    }
    if (!MoveFileExW(partPath.c_str(), destination.c_str(),
                     MOVEFILE_WRITE_THROUGH)) {
        download_detail::setError(
            error, L"The download verified but cannot be renamed to " +
                       destination + L": " + windowsError(GetLastError()) +
                       L" The verified .part file was kept.");
        return false;
    }
    if (result) {
        result->bytes = total;
        result->sha1Hex = digest;
    }
    if (error) error->clear();
    return true;
}

}  // namespace kiki::native
