#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "InsiderArtworkDownload.h"
#include "insider/AchievementSeeds.h"
#include "insider/InsiderBadgesIndex.h"
#include "insider/InsiderAvatarsIndex.h"
#include "modules/updates/download/WindowsHttpRequest.h"
#include "modules/launchpad/backglass/TransliteImage.h"

#include <objbase.h>
#include <algorithm>
#include <chrono>
#include <set>
#include <thread>
#include <vector>

namespace kiki::native::insider_artwork {
namespace {
using detail::Response;

Response getImage(const std::wstring &url) {
    using namespace download_detail;
    HttpExchange request;
    request.allowSternHosts = true;
    request.manageCookiesManually = true;
    request.followRedirects = false;
    request.acceptAnyStatus = true;
    InternetHandle session, connection, handle;
    HttpResponse response;
    Response result;
    if (!exchange(url, request, &session, &connection, &handle, &response, &result.error))
        return result;
    result.status = response.status;
    if (response.status != 200) return result;
    if (response.hasContentLength && response.contentLength > maxBytes) {
        result.error = L"Stern returned an image larger than 2 MiB.";
    } else if (!readBody(handle.value, maxBytes, &result.body, &result.error) ||
               (response.hasContentLength && response.contentLength != result.body.size())) {
        result.body.clear();
        if (result.error.empty()) result.error = L"The image download was incomplete.";
    }
    return result;
}

bool ordinary(const fs::path &path) {
    for (auto current = path; !current.empty();) {
        const DWORD attrs = GetFileAttributesW(current.c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES) {
            const DWORD reason = GetLastError();
            if (reason != ERROR_FILE_NOT_FOUND && reason != ERROR_PATH_NOT_FOUND) return false;
        } else if (attrs & FILE_ATTRIBUTE_REPARSE_POINT) return false;
        const auto parent = current.parent_path();
        if (parent == current) break;
        current = parent;
    }
    return true;
}

// Use a sibling file and publish only after WIC has decoded the whole image.
// A previous cache entry or an imported ZIP is never a staging area.
struct Temporary {
    fs::path path;
    bool owned = false;
    ~Temporary() { if (owned) DeleteFileW(path.c_str()); }

    bool write(const char *bytes, std::size_t length) {
        HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) return false;
        owned = true;
        DWORD written = 0;
        bool ok = WriteFile(file, bytes, static_cast<DWORD>(length), &written, nullptr) &&
                  written == length;
        return CloseHandle(file) && ok;
    }
};

// Bound the declared canvas before asking the Windows decoder for pixels.
// WIC still has to decode the file and produce a bounded, valid PNG.
bool smallWebP(std::string_view body, unsigned limit) {
    if (body.size() < 25 || body.substr(0, 4) != "RIFF" || body.substr(8, 4) != "WEBP")
        return false;
    const auto le = [&](size_t offset, unsigned count) {
        std::uint32_t value = 0;
        for (unsigned i = 0; i < count; ++i)
            value |= std::uint32_t(static_cast<unsigned char>(body[offset + i])) << (8 * i);
        return value;
    };
    if (le(4, 4) != body.size() - 8 || le(16, 4) > body.size() - 20) return false;
    const auto type = body.substr(12, 4);
    if (type == "VP8L" && body[20] == 0x2f) {
        const auto dimensions = le(21, 4);
        return (dimensions & 0x3fff) < limit && ((dimensions >> 14) & 0x3fff) < limit;
    }
    if (body.size() < 30) return false;
    if (type == "VP8X" && le(16, 4) == 10 && !(body[20] & 2))
        return le(24, 3) < limit && le(27, 3) < limit;
    if (type != "VP8 " || body.substr(23, 3) != "\x9d\x01\x2a") return false;
    const auto w = le(26, 2) & 0x3fff, h = le(28, 2) & 0x3fff;
    return w && h && w <= limit && h <= limit;
}

bool save(const fs::path &target, const std::string &body, bool webp, unsigned limit,
          const std::function<bool()> &cancelled, std::wstring *error) {
    if (body.size() > maxBytes || !(webp ? smallWebP(body, limit) : png(body, limit))) {
        *error = L"Stern returned an unexpected image format or size.";
        return false;
    }
    const auto prefix = target.wstring() + L".tmp-" + std::to_wstring(GetCurrentProcessId()) +
                        L"-" + std::to_wstring(GetCurrentThreadId());
    Temporary source{prefix + (webp ? L".webp" : L".png")};
    Temporary converted{prefix + L".converted.png"};
    if (!source.write(body.data(), body.size())) {
        *error = L"The downloaded image could not be staged.";
        return false;
    }
    backglass::ImageBytes decoded;
    if (!backglass::transcodeToPng(source.path.wstring(), 0, &decoded, error, cancelled))
        return false;
    const auto *bytes = reinterpret_cast<const char *>(decoded.data());
    if (decoded.empty() || !png(std::string_view(bytes, decoded.size()), limit)) {
        *error = L"The decoded image is too large or invalid.";
        return false;
    }
    if (webp && !converted.write(bytes, decoded.size())) {
        *error = L"The converted badge could not be saved.";
        return false;
    }
    if (cancelled()) return false;
    auto &ready = webp ? converted : source;
    if (!ordinary(target) ||
        !MoveFileExW(ready.path.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        *error = L"The image cache could not be updated.";
        return false;
    }
    ready.owned = false;
    return true;
}

std::vector<const Asset *> select(const Request &request) {
    std::vector<const Asset *> result;
    if (request.kind == Kind::Avatars && request.family.empty()) {
        for (const auto &item : kAvatars) result.push_back(&item);
    } else if (request.kind == Kind::Badges && !request.family.empty()) {
#ifdef KIKI_TEST_WEBP_BADGE
        // Exercise conversion even when the reviewed catalog contains only PNGs.
        static constexpr Asset sample{"WEBP_FIXTURE/sample.png", "sample.webp", "sample.png"};
        if (request.family == "WEBP_FIXTURE") return {&sample};
#endif
        const auto family = achievementBadgeFamily(request.family);
        std::set<std::string_view> seen;
        for (const auto &item : kBadges) {
            if (item.key.substr(0, item.key.find('/')) != family) continue;
            if (seen.insert(item.object).second) result.push_back(&item);
        }
    }
    return result;
}

bool installed(const fs::path &data, Kind kind, const Asset &item) {
    std::string bytes;
    const auto file = directory(data, kind) / item.cache;
    if (ordinary(file) && readPng(file, &bytes, kind == Kind::Badges ? 2048 : 512)) return true;
    if (kind != Kind::Badges) return false;
    const auto legacy = legacyBadge(data / L"assets/achievements", item);
    return ordinary(legacy) && readPng(legacy, &bytes);
}

struct ComApartment {
    HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ~ComApartment() { if (SUCCEEDED(init)) CoUninitialize(); }
};
}  // namespace

Inventory inspect(const fs::path &data, const Request &request) {
    Inventory inventory;
    if (!data.is_absolute()) return inventory;
    for (const auto *item : select(request)) {
        ++inventory.total;
        if (installed(data, request.kind, *item)) ++inventory.installed;
    }
    return inventory;
}

Result detail::run(const fs::path &data, const Request &request, const Progress &progress,
                   const Fetch &fetch, const Pace &pace) {
    Result result;
    const auto items = select(request);
    if (items.empty()) {
        result.message = L"Select one game with a catalog, or choose the avatar gallery.";
        return result;
    }
    const bool badges = request.kind == Kind::Badges;
    const auto folder = directory(data, request.kind);
    std::error_code ec;
    if (!data.is_absolute() || !ordinary(folder) ||
        (!fs::create_directories(folder, ec) && ec) || !ordinary(folder)) {
        result.message = L"The local artwork folder is unavailable or redirected.";
        return result;
    }
    const std::wstring prefix = badges
        ? L"https://stern-static-prod.s3.amazonaws.com/stern-assets/icons/"
        : L"https://stern-static-prod.s3.amazonaws.com/stern-assets/avatars/";
    const auto limit = badges ? 2048u : 512u;
    const ComApartment apartment;
    if (FAILED(apartment.init) && apartment.init != RPC_E_CHANGED_MODE) {
        result.message = L"Windows could not start the image decoder.";
        return result;
    }
    unsigned requested = 0;
    for (const auto *item : items) {
        const auto done = result.saved + result.cached + result.unavailable;
        const std::wstring status = (badges ? L"Game badges  " : L"Player avatars  ") +
                                    std::to_wstring(done + 1) + L" / " + std::to_wstring(items.size());
        const auto cancelled = [&] {
            if (progress && !progress(status, static_cast<unsigned>(done * 100 / items.size())))
                result.cancelled = true;
            return result.cancelled;
        };
        if (cancelled()) break;
        const auto target = folder / item->cache;
        if (!ordinary(target)) {
            result.message = L"The local artwork file is unavailable or redirected.";
            break;
        }
        if (!request.replace && installed(data, request.kind, *item)) {
            ++result.cached;
            continue;
        }
        if (requested++) {
            pace();
            if (cancelled()) break;
        }
        const auto response = fetch(prefix + std::wstring(item->object.begin(), item->object.end()));
        if (cancelled()) break;
        if (!response.error.empty()) {
            result.message = response.error;
            break;
        }
        if (response.status == 404 || response.status == 410) {
            ++result.unavailable;
            continue;
        }
        if (response.status != 200) {
            result.message = response.status == 429 || response.status == 503
                ? L"Stern is busy or limiting requests. Try again later."
                : L"Stern returned HTTP " + std::to_wstring(response.status) + L".";
            break;
        }
        const bool webp = item->object.size() > 5 && item->object.substr(item->object.size()-5) == ".webp";
        if (!save(target, response.body, webp, limit, cancelled, &result.message)) break;
        ++result.saved;
    }
    if (result.unavailable && result.message.empty())
        result.message = std::to_wstring(result.unavailable) + L" images were unavailable from Stern.";
    if (!result.cancelled && result.message.empty() && progress) progress(L"Artwork ready", 100);
    return result;
}

Result download(const fs::path &data, const Request &request, const Progress &progress) {
    return detail::run(data, request, progress, getImage, [] {
        std::this_thread::sleep_for(std::chrono::milliseconds(350));
    });
}
}  // namespace kiki::native::insider_artwork
