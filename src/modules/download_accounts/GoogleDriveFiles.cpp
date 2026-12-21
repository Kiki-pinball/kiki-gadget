#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "GoogleDriveFiles.h"
#include "platform/windows/CentralDataRoot.h"
#include "platform/windows/PortableEnvironment.h"
#include <algorithm>
#include <charconv>
#include <set>
#include <map>
#include "core/SignedUpdateContract.h"

namespace kiki::native::google_drive {
namespace {
std::string field(const json::Value &document, const char *key) {
    const auto *item = document.find(key);
    return item && item->isString() ? item->string() : std::string();
}
bool validId(const std::wstring &id) {
    return !id.empty() && id.size() < 256 && std::all_of(id.begin(), id.end(), [](wchar_t c) {
        return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') || c == L'-' || c == L'_';
    });
}
bool fail(std::wstring *error, const wchar_t *message) { if (error) *error = message; return false; }
}
std::wstring windowsFileName(std::wstring_view name) {
    if (name.empty()) return {};
    std::wstring base(name.substr(0, name.find(L'.')));
    while (!base.empty() && base.back() == L' ') base.pop_back();
    for (auto &c : base) if (c >= L'a' && c <= L'z') c -= L'a' - L'A';
    const bool device = base == L"CON" || base == L"PRN" || base == L"AUX" || base == L"NUL" ||
        base == L"CONIN$" || base == L"CONOUT$" ||
        (base.size() == 4 && (base.substr(0, 3) == L"COM" || base.substr(0, 3) == L"LPT") &&
         std::wstring_view(L"123456789\u00b9\u00b2\u00b3").find(base[3]) != std::wstring_view::npos);
    const auto last = name.find_last_not_of(L" .");
    constexpr wchar_t hex[] = L"0123456789ABCDEF";
    std::wstring leaf;
    for (size_t i = 0; i < name.size(); ++i) {
        const wchar_t c = name[i];
        const bool escape = c < 32 || c == 127 || c == L'~' ||
            std::wstring_view(L"/\\:<>\"|?*").find(c) != std::wstring_view::npos ||
            ((c == L'.' || c == L' ') && (last == std::wstring_view::npos || i > last)) ||
            (device && i == 0);
        if (!escape) leaf += c;
        else {
            leaf += L'~';
            for (int shift = 12; shift >= 0; shift -= 4) leaf += hex[(c >> shift) & 15];
        }
    }
    // Leave space for .part and staging suffixes. Hash the full name rather
    // than truncate it into another file; keep ordinary extensions recognizable.
    if (leaf.size() > 180) {
        const auto dot = leaf.rfind(L'.');
        const auto extension = dot != std::wstring::npos && leaf.size() - dot <= 16
            ? leaf.substr(dot) : std::wstring();
        std::string digest;
        if (!update::sha256Bytes(utf8(std::wstring(name)), &digest, nullptr)) return {};
        leaf = L"~long-" + wide(digest) + extension;
    }
    return leaf;
}

std::wstring localFileName(const DriveEntry &entry) {
    return entry.localName.empty() ? windowsFileName(entry.name) : entry.localName;
}

bool parseApiFiles(const json::Value &document, std::vector<DriveEntry> *entries,
                    std::string *nextPage, std::wstring *error, size_t *skipped) {
    if (skipped) *skipped = 0;
    const auto *files = document.find("files");
    const auto *incomplete = document.find("incompleteSearch");
    const auto *token = document.find("nextPageToken");
    if (!entries || !nextPage || !files || !files->isArray() ||
        (incomplete && (!incomplete->isBoolean() || incomplete->boolean())) ||
        (token && !token->isString()))
        return fail(error, L"Google returned an incomplete or invalid folder listing.");
    std::vector<DriveEntry> parsed;
    std::set<std::wstring> seen;
    for (const auto &entry : *entries) seen.insert(entry.id);
    size_t rejected = 0;
    for (const auto &file : files->array()) {
        const auto mime = field(file, "mimeType");
        if (mime == "application/vnd.google-apps.shortcut") continue;
        DriveEntry entry{wide(field(file, "id")), wide(field(file, "name")), mime == "application/vnd.google-apps.folder"};
        if (!file.isObject() || !validId(entry.id) || entry.name.empty() || mime.empty() ||
            !seen.insert(entry.id).second) {
            ++rejected;
            continue;
        }
        entry.mimeType = wide(mime);
        entry.sha256 = field(file, "sha256Checksum");
        entry.localName = windowsFileName(entry.name);
        if (entry.localName.empty()) { ++rejected; continue; }
        parsed.push_back(std::move(entry));
    }
    entries->insert(entries->end(), parsed.begin(), parsed.end());
    // Recompute across pages so order, case-only differences and duplicate
    // Drive names cannot make two distinct file IDs share a Windows path.
    struct WindowsLess {
        bool operator()(const std::wstring &a, const std::wstring &b) const {
            return CompareStringOrdinal(a.data(), static_cast<int>(a.size()),
                b.data(), static_cast<int>(b.size()), TRUE) == CSTR_LESS_THAN;
        }
    };
    std::map<std::wstring, size_t, WindowsLess> counts;
    for (auto &entry : *entries) {
        entry.localName = windowsFileName(entry.name);
        ++counts[entry.localName];
    }
    for (auto &entry : *entries) if (counts[entry.localName] > 1) {
        const auto dot = entry.localName.rfind(L'.');
        const auto extension = dot != std::wstring::npos && entry.localName.size() - dot <= 16
            ? entry.localName.substr(dot) : std::wstring();
        std::string digest;
        if (!update::sha256Bytes(utf8(entry.id), &digest, nullptr)) { entry.localName.clear(); continue; }
        entry.localName = L"~id-" + wide(digest) + extension;
    }
    entries->erase(std::remove_if(entries->begin(), entries->end(), [&](const DriveEntry &entry) {
        if (!entry.localName.empty()) return false;
        ++rejected; return true;
    }), entries->end());
    *nextPage = token ? token->string() : std::string();
    if (skipped) *skipped = rejected;
    if (error) error->clear();
    return true;
}
bool listGoogleFolder(const std::wstring &id, std::vector<DriveEntry> *entries,
                       std::wstring *error, const google_drive::Log &log) {
    if (!validId(id)) return fail(error, L"The Google Drive folder ID is invalid.");
    google_drive::Session session(centralDataRoot());
    std::vector<DriveEntry> result;
    std::string page;
    std::set<std::string> seen;
    for (unsigned count = 0; count < 100; ++count) {
        const auto url = std::wstring(kGatewayUrl) + L"folders/" + id +
            (page.empty() ? std::wstring() : L"?page_token=" + wide(google_drive::encode(page)));
        json::Value document;
        size_t skipped = 0;
        if (!session.getJson(url, &document, error, log) ||
            !parseApiFiles(document, &result, &page, error, &skipped)) return false;
        if (skipped && log) log(L"[Google Drive] Skipped " + std::to_wstring(skipped) +
            L" invalid or duplicate listing item(s); remaining items are available.");
        if (page.empty()) { *entries = std::move(result); return true; }
        if (!seen.insert(page).second) return fail(error, L"Google repeated a folder page token.");
    }
    return fail(error, L"Google's folder listing exceeded 100 pages.");
}
bool googleFileSize(const std::wstring &id, std::uint64_t *bytes,
                     std::wstring *error, const google_drive::Log &log) {
    if (!validId(id)) return fail(error, L"The Google Drive file ID is invalid.");
    google_drive::Session session(centralDataRoot());
    json::Value document;
    if (!session.getJson(std::wstring(kGatewayUrl) + L"files/" + id, &document, error, log)) return false;
    const auto size = field(document, "size");
    std::uint64_t parsed = 0;
    const auto converted = std::from_chars(size.data(), size.data()+size.size(), parsed);
    if (converted.ec != std::errc() || converted.ptr != size.data()+size.size() || !parsed)
        return fail(error, L"Google did not return a valid binary file size.");
    *bytes = parsed; return true;
}
namespace {
bool downloadVerifiedGoogleContent(Session &session, const std::wstring &id, const std::wstring &destination,
                                   std::uint64_t expectedBytes, const std::string &expectedSha256,
                                   std::wstring *error, const DownloadProgress &progress,
                                   const google_drive::Log &log, const DownloadDigest *memberDigest) {
    if (!validId(id)) return fail(error, L"The Google Drive file ID is invalid.");
    if (memberDigest && !*memberDigest) return fail(error, L"A ROM set requires a receipt verifier.");
    std::string token;
    if (!session.identityToken(&token, error, log)) return false;
    const std::vector<std::wstring> headers{L"Authorization: Bearer " + wide(token)};
    const DownloadResponseError failure = [token](unsigned status, std::string_view body) {
        json::Value document;
        json::parse(body, &document, nullptr, 64 * 1024);
        return google_drive::responseError(L"download", status, document, {token});
    };
    if (memberDigest)
        return downloadVerifiedFileWithDigest(romSetDownloadUrl(id), destination, expectedBytes,
            expectedSha256, error, progress, {}, headers, failure, *memberDigest);
    return downloadVerifiedFile(std::wstring(kGatewayUrl) + L"files/" + id + L"/content",
        destination, expectedBytes, expectedSha256, error, progress, {}, headers, failure);
}
}  // namespace

bool downloadSystemArchive(Session &session, const std::wstring &id, const std::wstring &destination,
                           std::uint64_t expectedBytes, const std::string &expectedSha256,
                           std::wstring *error, const DownloadProgress &progress) {
    return downloadVerifiedGoogleContent(session, id, destination, expectedBytes, expectedSha256,
                                         error, progress, {}, nullptr);
}

bool downloadVerifiedGoogleFile(const std::wstring &id, const std::wstring &destination,
                                 std::uint64_t expectedBytes, const std::string &expectedSha256,
                                 std::wstring *error, const DownloadProgress &progress,
                                 const google_drive::Log &log) {
    Session session(centralDataRoot());
    return downloadVerifiedGoogleContent(session, id, destination, expectedBytes, expectedSha256, error,
                                         progress, log, nullptr);
}

bool downloadVerifiedGoogleRomSet(const std::wstring &id, const std::wstring &destination,
                                  std::uint64_t expectedBytes, const std::string &expectedSha256,
                                  std::wstring *error, const DownloadProgress &progress,
                                  const DownloadDigest &memberSourceDigest,
                                  const google_drive::Log &log) {
    Session session(centralDataRoot());
    return downloadVerifiedGoogleContent(session, id, destination, expectedBytes, expectedSha256, error,
                                         progress, log, &memberSourceDigest);
}

bool downloadGoogleFile(const std::wstring &id, const std::wstring &destination,
                         std::uint64_t expectedBytes, ResumableDownloadResult *result,
                         std::wstring *error, const DownloadProgress &progress,
                         const google_drive::Log &log) {
    if (!validId(id) || !expectedBytes) return fail(error, L"The Google download requires a valid file ID and verified size.");
    google_drive::Session session(centralDataRoot()); std::string token;
    if (!session.identityToken(&token, error, log)) return false;
    json::Value metadata;
    if (!session.getJson(std::wstring(kGatewayUrl) + L"files/" + id, &metadata, error, log)) return false;
    const auto sha1 = field(metadata, "sha1Checksum");
    if (sha1.size() != 40 || !std::all_of(sha1.begin(), sha1.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }))
        return fail(error, L"Google did not supply a checksum for this binary file; the download cannot be verified.");
    const bool ok = downloadResumableFile(std::wstring(kGatewayUrl) + L"files/" + id + L"/content",
        destination, expectedBytes, sha1, result, error, progress, {L"Authorization: Bearer " + wide(token)},
        [token](unsigned status, std::string_view body) {
            json::Value document;
            json::parse(body, &document, nullptr, 64 * 1024);
            return google_drive::responseError(L"download", status, document, {token});
        });
    if (log) log(ok ? L"[download-account] provider=GoogleDrive stage=download result=success" : L"[download-account] provider=GoogleDrive stage=download result=failure " + (error ? *error : L"Download failed."));
    return ok;
}
}
