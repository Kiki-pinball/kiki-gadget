#include "ArtworkDownload.h"
#include "modules/updates/download/Download.h"
#include "modules/updates/download/WindowsHttpRequest.h"
#include "modules/download_accounts/GoogleDriveFiles.h"
#include "platform/windows/CentralDataRoot.h"
#include "modules/game_import/archive/zip/Zip.h"
#include "core/SignedUpdateContract.h"
#include "platform/windows/PortableEnvironment.h"
#include <map>
#include <set>
#include <objidl.h>
#include <gdiplus.h>

namespace kiki::native::artwork {
namespace fs = std::filesystem;
namespace {
bool fail(std::wstring *error, const wchar_t *message) {
    if (error) *error = message;
    return false;
}
bool ordinaryParents(fs::path path) {
    while (!path.empty()) {
        const auto attributes = GetFileAttributesW(path.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
        const auto parent = path.parent_path();
        if (parent == path) break;
        path = parent;
    }
    return true;
}
struct Staging {
    fs::path directory;
    ~Staging() { if (!directory.empty()) { std::error_code ec; fs::remove_all(directory, ec); } }
};
struct Lock {
    HANDLE file = INVALID_HANDLE_VALUE;
    ~Lock() { if (file != INVALID_HANDLE_VALUE) CloseHandle(file); }
};

void renameArtworkDirectory(const fs::path &from, const fs::path &to,
                            std::error_code &error) {
    // Windows can briefly deny a directory move just after its extracted
    // images are closed. Retry only access/sharing errors, without relaxing
    // permissions or hiding a persistent lock. Use the same policy to restore.
    const auto deadline = GetTickCount64() + 2000;
    for (;;) {
        fs::rename(from, to, error);
        const bool temporarilyBlocked = error == std::errc::permission_denied ||
            error == std::errc::device_or_resource_busy;
        if (!error || !temporarilyBlocked || GetTickCount64() >= deadline) return;
        Sleep(50);
    }
}
}

// Download the original public product photos on demand. The release contains
// only placement data and pins. Never merge a partial result into a local pack.
bool prepareTopper(const fs::path &data, PublicTopper game, std::wstring *error,
                   const Progress &progress) {
    struct Photo { const wchar_t *file, *url; uint64_t bytes; const char *hash; };
    // flipnoutpinball.com/product-page/dungeons-dragons-pinball-interactive-topper-accessory
    static constexpr Photo poses[] = {
        {L"closed-original.jpg", L"https://static.wixstatic.com/media/2f5381_07c0c3c841c645f0aa874cf0bbc678d1~mv2.jpg",
         17480552, "69fe85b9d6e61019152a52b5f4837d313c159a6ddab2961e51ca0ad700320b57"},
        {L"treasure-original.jpg", L"https://static.wixstatic.com/media/2f5381_7742b92ceab54f1fa1c81aad2b698d37~mv2.jpg",
         17970910, "0c06f5d8d87f72b92a827ebfe332667331dd71c37aca7fd825dd361b13631980"},
        {L"mimic-original.jpg", L"https://static.wixstatic.com/media/2f5381_8982f9b885694958ac05691039115b47~mv2.jpg",
         17984528, "f8a6f538bda08f4b3932061f5fba2ea139334654975dee8d5d39190d17248165"}
    };
    static constexpr Photo venom = {L"Venom04.jpg",
        L"https://shop.sternpinball.com/cdn/shop/files/Venom04.jpg?v=1742138159",
        224721, "7d03ac57c557205deaf1576cdb92de9bd9821d79cf552180f2a0931c8c982c3a"};
    const bool dnd = game == PublicTopper::Dungeons;
    const auto assets = data / L"assets";
    const auto dest = assets / (dnd ? dnd_topper.id : L"venom_topper");
    if (!data.is_absolute() || !ordinaryParents(dest))
        return fail(error, L"The artwork folder is unavailable or redirected.");
    fs::create_directories(assets);
    Lock lock;
    lock.file = CreateFileW((dest.wstring() + L".lock").c_str(), GENERIC_WRITE, 0,
                            nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (lock.file == INVALID_HANDLE_VALUE) return fail(error, L"Another Gadget is installing this artwork.");
    std::error_code ec;
    if (fs::exists(dest, ec)) {
        if (dnd ? installed(data, dnd_topper) : fs::is_regular_file(dest / L"frame.png", ec)) return true;
        if (!fs::is_empty(dest, ec) || ec)
            return fail(error, L"The existing topper folder is incomplete. Move it aside and retry.");
    }
    const auto stage = assets / (L"photos-" + std::to_wstring(GetCurrentProcessId()) +
                                  L"-" + std::to_wstring(GetTickCount64()));
    if (!fs::create_directory(stage, ec)) return fail(error, L"Cannot stage the topper artwork.");
    Staging cleanup{stage};
    const auto folder = dnd ? stage / L"DUNGEONS_AND_DRAGONS_LE/topper-presentation" : stage;
    fs::create_directories(folder);
    const unsigned count = dnd ? 3 : 1;
    for (unsigned i = 0; i < count; ++i) {
        const auto &photo = dnd ? poses[i] : venom;
        if (!dnd) {
            // Like the avatar picker, only an explicit photo request can read
            // this fixed Stern URL. No redirects, cookies or account headers.
            if (progress && !progress(L"Downloading the Venom photo from Stern", 5)) return false;
            download_detail::HttpExchange request;
            request.allowSternHosts = true;
            request.followRedirects = false;
            request.manageCookiesManually = true;
            download_detail::InternetHandle session, connection, handle;
            download_detail::HttpResponse response;
            if (!download_detail::exchange(venom.url, request, &session, &connection,
                                           &handle, &response, error)) return false;
            std::string bytes, digest;
            if (response.status != 200 ||
                !download_detail::readBody(handle.value, venom.bytes, &bytes, error) ||
                bytes.size() != venom.bytes || !update::sha256Bytes(bytes, &digest) || digest != venom.hash)
                return fail(error, L"Stern's Venom photo could not be verified. Existing artwork was preserved.");
            std::ofstream file(folder / venom.file, std::ios::binary);
            file.write(bytes.data(), bytes.size());
            file.close();
            if (!file) return fail(error, L"Cannot save the Venom photo.");
            continue;
        }
        if (!downloadVerifiedFile(photo.url, (folder / photo.file).wstring(), photo.bytes, photo.hash,
            error, [&](uint64_t bytes) {
                return !progress || progress(L"Downloading topper photo " + std::to_wstring(i + 1) +
                    L" of " + std::to_wstring(count), unsigned((90 * i + 90 * bytes / photo.bytes) / count));
            })) return false;
    }
    if (progress && !progress(L"Preparing the live topper", 95)) return false;
    if (dnd) {
        std::ofstream marker(stage / L".complete", std::ios::binary);
        marker << dnd_topper.revision << '\n';
        marker.close();
        Pack staged = dnd_topper;
        const auto name = stage.filename().wstring();
        staged.id = name.c_str();
        if (!marker || !installed(data, staged)) return fail(error, L"Topper inventory verification failed.");
    } else {
        // Stern's square product photo includes the cabinet below the topper.
        // Crop locally at original resolution. The LCD is relative to this crop.
        Gdiplus::Bitmap source((stage / venom.file).c_str());
        std::unique_ptr<Gdiplus::Bitmap> frame(source.Clone(90, 259, 810, 308, PixelFormat24bppRGB));
        constexpr CLSID png{0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
        if (!frame || frame->Save((stage / L"frame.png").c_str(), &png, nullptr) != Gdiplus::Ok)
            return fail(error, L"Could not prepare the Venom topper frame.");
    }
    if (progress && !progress(L"Saving the topper", 99)) return false;
    if (fs::is_directory(dest, ec) && fs::is_empty(dest, ec)) fs::remove(dest, ec);
    renameArtworkDirectory(stage, dest, ec);
    if (ec) return fail(error, L"Could not save the topper. Existing artwork was preserved.");
    cleanup.directory.clear();
    return true;
}

bool install(const fs::path &data, const Pack &pack, const fs::path &archive,
              std::wstring *error, const Progress &progress) {
    if (data.empty() || !data.is_absolute() || !ordinaryParents(data / L"assets"))
        return fail(error, L"The artwork folder is unavailable or redirected.");
    if (progress && !progress(L"Checking artwork", 0)) return false;
    std::error_code ec;
    std::string digest;
    if (fs::file_size(archive, ec) != pack.bytes || ec ||
        !update::sha256File(archive.wstring(), &digest, error) || digest != pack.sha256)
        return fail(error, L"This artwork pack is incomplete or does not match this Gadget build.");
    std::vector<zip::ArchiveMember> members;
    if (!zip::inspectArchive(archive.wstring(), &members, error)) return false;
    Inventory expected;
    if (pack.inventory) {
        for (const auto &member : members)
            if (!member.directory && !expected.emplace(member.name, member.uncompressedBytes).second)
                return fail(error, L"The artwork pack contains duplicate files.");
        if (!matchesInventory(pack, expected))
            return fail(error, L"The artwork inventory does not match this release.");
    } else {
        for (unsigned i = 0; i < pack.count; ++i)
            expected.emplace(utf8(pack.files[i].path), pack.files[i].bytes);
    }
    std::set<std::string> seen;
    for (const auto &member : members) {
        if (member.directory) {
            // Some distributors include explicit directory entries. Accept only
            // parents of catalogued files; the ZIP reader validates paths too.
            bool parent = false;
            for (const auto &[name, bytes] : expected)
                if (name.rfind(member.name, 0) == 0 &&
                    !member.name.empty() && member.name.back() == '/') parent = true;
            if (!parent) return fail(error, L"The artwork pack has an unexpected directory.");
            continue;
        }
        const auto found = expected.find(member.name);
        if (found == expected.end() || found->second != member.uncompressedBytes)
            return fail(error, L"The artwork pack has an unexpected file.");
        if (!seen.insert(member.name).second)
            return fail(error, L"The artwork pack contains duplicate files.");
    }
    if (seen.size() != expected.size()) return fail(error, L"The artwork pack is missing files.");
    const auto assets = data / L"assets";
    fs::create_directories(assets, ec);
    if (ec) return fail(error, L"Could not create the artwork folder.");
    Lock lock;
    lock.file = CreateFileW((assets / (std::wstring(pack.id) + L".lock")).c_str(), GENERIC_WRITE,
        0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (lock.file == INVALID_HANDLE_VALUE) return fail(error, L"Another Gadget is installing this artwork. Try again shortly.");
    const auto stage = assets / (std::wstring(pack.id) + L".staging-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    Staging staging;
    zip::ArchiveResult result;
    if (!zip::extractArchive(archive.wstring(), stage.wstring(), pack.expandedBytes, &result, error,
        [&](uint64_t done, uint64_t total, uint64_t, uint64_t) {
            return !progress || progress(L"Installing artwork", total ? static_cast<unsigned>(done * 100 / total) : 0);
        })) return false;
    staging.directory = stage;
    if (progress && !progress(L"Finishing artwork", 100)) return false;
    {
        std::ofstream marker(staging.directory / L".complete", std::ios::binary);
        marker << pack.revision << '\n';
        marker.close();
        if (!marker) return fail(error, L"Could not finish installing artwork.");
    }
    const auto destination = root(data, pack);
    if (!ordinaryParents(destination)) return fail(error, L"The artwork destination is redirected.");
    const auto previousPath = assets / (std::wstring(pack.id) + L".previous-" + std::to_wstring(GetTickCount64()));
    Staging previous;
    const bool exists = fs::exists(destination, ec);
    if (ec) return fail(error, L"Could not inspect installed artwork.");
    if (exists) {
        renameArtworkDirectory(destination, previousPath, ec);
        if (ec) return fail(error, L"Artwork is in use. Close other Gadget windows and try again.");
        previous.directory = previousPath;
    }
    renameArtworkDirectory(staging.directory, destination, ec);
    if (ec) {
        if (exists) {
            std::error_code restore;
            renameArtworkDirectory(previous.directory, destination, restore);
            if (restore) previous.directory.clear();
        }
        return fail(error, L"Could not activate the downloaded artwork.");
    }
    staging.directory.clear();
    if (error) error->clear();
    return true;
}

bool download(const fs::path &data, const Pack &pack, std::wstring *error, const Progress &progress,
              const std::wstring &sourceFileId) {
    if (std::wstring_view(pack.id) == achievements.id)
        return fail(error, L"Choose a game in Achievements to download its badges from Stern.");
    if (progress && !progress(L"Finding artwork on Google Drive", 0)) return false;
    const auto cache = data / L"cache";
    if (!ordinaryParents(cache)) return fail(error, L"The download folder is redirected.");
    std::error_code ec;
    fs::create_directories(cache, ec);
    if (ec) return fail(error, L"Could not create the download folder.");
    const auto archive = cache / (std::wstring(pack.filename) + L"." + std::to_wstring(GetCurrentProcessId()) + L".download");
    const auto downloading = [&](uint64_t done) {
        return !progress || progress(L"Downloading artwork", static_cast<unsigned>(done * 100 / pack.bytes));
    };
    // The download APIs use CREATE_NEW; never remove a file left by another operation.
    // The artwork folder is not link-shared (the Drive left link-sharing on
    // 2026-09-11), so the listing and the download both go through the
    // Shared Library file service with Gadget's Google sign-in. The pack must
    // appear exactly once under its compiled filename.
    if (!*google_drive::kGatewayUrl)
        return fail(error, L"This build has no artwork download. Import a downloaded pack instead.");
    const google_drive::Session account(centralDataRoot());
    if (!account.account().signedIn)
        return fail(error, L"Sign in through Options > Shared Library, then retry the artwork download. You can also import a downloaded pack instead.");
    std::wstring fileId = sourceFileId;
    if (fileId.empty()) {
        if (!*folderUrl) {
            if (error) *error = L"The artwork folder is not configured.";
            return false;
        }
        const std::wstring folder(folderUrl);
        std::vector<google_drive::DriveEntry> entries;
        if (!google_drive::listGoogleFolder(folder.substr(folder.find_last_of(L'/') + 1), &entries, error))
            return false;
        size_t matches = 0;
        for (const auto &entry : entries)
            if (!entry.folder && entry.name == pack.filename) { fileId = entry.id; ++matches; }
        if (matches != 1)
            return fail(error, L"The required artwork pack is unavailable or duplicated in Google Drive. You can import a downloaded pack instead.");
    }
    if (!google_drive::downloadVerifiedGoogleFile(fileId, archive.wstring(), pack.bytes, pack.sha256, error, downloading))
        return false;
    const bool ok = install(data, pack, archive, error, progress);
    DeleteFileW(archive.c_str());
    return ok;
}
}
