#include "ArtworkDownload.h"
#include "modules/updates/download/Download.h"
#include "modules/download_accounts/GoogleDriveFiles.h"
#include "platform/windows/CentralDataRoot.h"
#include "modules/game_import/archive/zip/Zip.h"
#include "core/SignedUpdateContract.h"
#include "platform/windows/PortableEnvironment.h"
#include <map>
#include <set>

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
