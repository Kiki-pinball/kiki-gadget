#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "RomBundleDetail.h"

#include "core/Json.h"
#include "modules/game_import/package/Package.h"
#include "modules/game_import/package/SidxIdentity.h"
#include "modules/game_library/inspection/RootInspection.h"
#include "platform/windows/PortableEnvironment.h"

#include <algorithm>
#include <cctype>
#include <cwctype>
#include <filesystem>
#include <utility>

namespace fs = std::filesystem;

namespace kiki::native::rom_bundle {
namespace {

void setError(std::wstring *error, const std::wstring &message) {
    if (error) *error = message;
}

std::wstring lower(std::wstring value) {
    std::transform(value.begin(), value.end(), value.begin(), towlower);
    return value;
}

bool validGameId(std::string_view value) {
    return !value.empty() && value.size() <= 128 &&
        std::all_of(value.begin(), value.end(), [](unsigned char character) {
            return (character >= 'a' && character <= 'z') ||
                   (character >= '0' && character <= '9') ||
                   character == '_';
        });
}

bool validVersion(std::string_view value) {
    return !value.empty() && value.size() <= 128 &&
        std::all_of(value.begin(), value.end(), [](unsigned char character) {
            return character >= 0x21 && character <= 0x7e &&
                   character != '/' && character != '\\';
        });
}

bool validSha256(std::string_view value) {
    return value.size() == 64 &&
        std::all_of(value.begin(), value.end(), [](unsigned char character) {
            return (character >= '0' && character <= '9') ||
                   (character >= 'a' && character <= 'f');
        });
}

std::wstring stagingPath(const std::wstring &destination) {
    const std::wstring suffix = L".kiki-rom-staging-" +
        std::to_wstring(GetCurrentProcessId()) + L"-" +
        std::to_wstring(GetTickCount64());
    return destination + suffix;
}

std::wstring nativePath(const std::wstring &path) {
    if (path.rfind(L"\\\\?\\", 0) == 0) return path;
    std::error_code failure;
    std::wstring value = fs::absolute(fs::path(path), failure).wstring();
    if (failure) value = path;
    std::replace(value.begin(), value.end(), L'/', L'\\');
    if (value.rfind(L"\\\\", 0) == 0)
        return L"\\\\?\\UNC\\" + value.substr(2);
    return L"\\\\?\\" + value;
}

bool inventoryDirectory(const std::wstring &path, unsigned depth,
                        std::uint64_t *files, std::uint64_t *directories,
                        std::uint64_t *bytes, std::wstring *error) {
    if (depth > 512) {
        setError(error, L"The Kiki ROM package directory tree is too deep.");
        return false;
    }
    std::wstring pattern = nativePath(path);
    if (pattern.back() != L'\\') pattern += L'\\';
    pattern += L'*';
    WIN32_FIND_DATAW found{};
    HANDLE search = FindFirstFileW(pattern.c_str(), &found);
    if (search == INVALID_HANDLE_VALUE) {
        const DWORD failure = GetLastError();
        if (failure == ERROR_FILE_NOT_FOUND) return true;
        setError(error, L"Kiki could not inventory the extracted ROM "
                        L"package: " + windowsError(failure));
        return false;
    }
    bool ok = true;
    do {
        if (wcscmp(found.cFileName, L".") == 0 ||
            wcscmp(found.cFileName, L"..") == 0)
            continue;
        if (found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
            setError(error,
                     L"The Kiki ROM package contains an unsupported reparse point.");
            ok = false;
            break;
        }
        const std::wstring child =
            (fs::path(path) / found.cFileName).wstring();
        if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            ++*directories;
            if (!inventoryDirectory(child, depth + 1, files, directories,
                                    bytes, error)) {
                ok = false;
                break;
            }
        } else {
            const std::uint64_t size =
                (static_cast<std::uint64_t>(found.nFileSizeHigh) << 32) |
                found.nFileSizeLow;
            if (*bytes > UINT64_MAX - size) {
                setError(error,
                         L"The Kiki ROM package byte count overflowed.");
                ok = false;
                break;
            }
            ++*files;
            *bytes += size;
        }
    } while (FindNextFileW(search, &found));
    const DWORD completion = GetLastError();
    FindClose(search);
    if (ok && completion != ERROR_NO_MORE_FILES) {
        setError(error, L"Kiki could not finish inventorying the extracted "
                        L"ROM package: " + windowsError(completion));
        return false;
    }
    return ok;
}

bool inventory(const fs::path &root, std::uint64_t *files,
               std::uint64_t *directories, std::uint64_t *bytes,
               std::wstring *error) {
    *files = 0;
    *directories = 1;
    *bytes = 0;
    return inventoryDirectory(root.wstring(), 0, files, directories, bytes,
                              error);
}

}  // namespace

namespace detail {

bool versionsMatch(std::string_view installed, std::string_view expected,
                   bool native) {
    // Native contracts own their version syntax. Only Stern
    // roots use the three-part numeric comparison from their package index.
    return native ? installed == expected
                  : package::dottedVersionsMatch(installed, expected);
}

bool parseManifest(std::string_view text, Manifest *manifest,
                   std::wstring *error) {
    if (!manifest) return false;
    *manifest = {};
    json::Value root;
    std::string parseError;
    if (!json::parse(text, &root, &parseError, kMaximumManifestBytes) ||
        !root.isObject() || root.object().size() != 6) {
        setError(error, L"The Kiki ROM package manifest is invalid: " +
                            wide(parseError));
        return false;
    }
    const json::Value *schema = root.find("schema");
    const json::Value *gameId = root.find("game_id");
    const json::Value *version = root.find("version");
    const json::Value *gameSha256 = root.find("game_sha256");
    const json::Value *files = root.find("files");
    const json::Value *bytes = root.find("bytes");
    if (!schema || !schema->isString() ||
        schema->string() != "kiki-rom/v1" || !gameId ||
        !gameId->isString() || !validGameId(gameId->string()) || !version ||
        !version->isString() || !validVersion(version->string()) ||
        !gameSha256 || !gameSha256->isString() ||
        !validSha256(gameSha256->string()) || !files ||
        !files->unsignedInteger(&manifest->files) || !manifest->files ||
        !bytes || !bytes->unsignedInteger(&manifest->bytes) ||
        !manifest->bytes || manifest->bytes > kMaximumExpandedBytes) {
        *manifest = {};
        setError(error,
                 L"The Kiki ROM package manifest has unsupported or missing values.");
        return false;
    }
    manifest->gameId = gameId->string();
    manifest->version = version->string();
    manifest->gameSha256 = gameSha256->string();
    if (error) error->clear();
    return true;
}

bool validateArchiveLayout(const std::vector<zip::ArchiveMember> &members,
                           std::wstring *error) {
    std::size_t manifests = 0;
    std::uint64_t expanded = 0;
    std::uint64_t payloadFiles = 0;
    for (const zip::ArchiveMember &member : members) {
        std::string name = member.name;
        std::replace(name.begin(), name.end(), '\\', '/');
        while (name.rfind("./", 0) == 0) name.erase(0, 2);
        std::string folded = name;
        std::transform(folded.begin(), folded.end(), folded.begin(),
                       [](unsigned char character) {
                           return static_cast<char>(std::tolower(character));
                       });
        if (folded == kManifestName) {
            if (name != kManifestName || member.directory ||
                member.uncompressedBytes > kMaximumManifestBytes) {
                setError(error,
                         L"The Kiki ROM package manifest entry is invalid.");
                return false;
            }
            ++manifests;
        } else if (!member.directory) {
            ++payloadFiles;
        }
        if (expanded > kMaximumExpandedBytes ||
            member.uncompressedBytes > kMaximumExpandedBytes - expanded) {
            setError(error,
                     L"The Kiki ROM package exceeds its extraction safety limit.");
            return false;
        }
        expanded += member.uncompressedBytes;
    }
    if (manifests != 1 || !payloadFiles) {
        setError(error,
                 L"The file is not a complete Kiki ROM package.");
        return false;
    }
    if (error) error->clear();
    return true;
}

}  // namespace detail

bool isPackagePath(const std::wstring &path) {
    return lower(fs::path(path).extension().wstring()) == L".kiki-rom";
}

bool inspectPackage(const std::wstring &packagePath, std::wstring *error, bool *native) {
    if (native) *native = false;
    if (packagePath.empty() || !isPackagePath(packagePath)) {
        setError(error, L"Choose a .kiki-rom package.");
        return false;
    }
    std::vector<zip::ArchiveMember> members;
    if (!zip::inspectArchive(packagePath, &members, error) ||
        !detail::validateArchiveLayout(members, error)) return false;
    for (const auto &member : members) {
        if (_stricmp(member.name.c_str(), "native-game.json") == 0) {
            setError(error, L"This package is incompatible with the selected runtime.");
            return false;
        }
    }
    return true;
}

bool extractPackage(const std::wstring &packagePath,
                    const std::wstring &destination, Result *result,
                    std::wstring *error, const ProgressCallback &progress) {
    if (!result || packagePath.empty() || destination.empty() ||
        !isPackagePath(packagePath)) {
        setError(error,
                 L"Choose a .kiki-rom package and a new extraction destination.");
        return false;
    }
    *result = {};
    if (GetFileAttributesW(destination.c_str()) != INVALID_FILE_ATTRIBUTES) {
        setError(error,
                 L"The Kiki ROM package destination must not already exist.");
        return false;
    }
    bool native = false;
    if (!inspectPackage(packagePath, error, &native)) return false;

    const std::wstring stage = stagingPath(destination);
    if (GetFileAttributesW(stage.c_str()) != INVALID_FILE_ATTRIBUTES) {
        setError(error,
                 L"A temporary Kiki ROM package destination already exists.");
        return false;
    }
    zip::ArchiveResult extracted;
    // Native Windows game packages have a case-unique inventory. They
    // do not need Linux filename semantics or an elevated NTFS case flag.
    const auto expand = native ? zip::extractArchive : zip::extractCaseSensitiveArchive;
    const bool unpacked = expand(
        packagePath, stage, detail::kMaximumExpandedBytes, &extracted, error,
        [&](std::uint64_t completedBytes, std::uint64_t totalBytes,
            std::uint64_t, std::uint64_t) {
            if (!progress) return true;
            Progress update;
            update.percent = totalBytes
                ? static_cast<unsigned>(std::min<std::uint64_t>(
                      95, completedBytes * 95 / totalBytes))
                : 0;
            update.phase = L"Installing verified Kiki ROM package";
            update.currentFile = packagePath;
            return progress(update);
        });
    if (!unpacked) return false;

    const auto discard = [&]() { zip::removeExtractedTree(stage); };
    const fs::path manifestPath = fs::path(stage) / wide(detail::kManifestName);
    std::vector<std::uint8_t> manifestBytes;
    Manifest manifest;
    if (!package::readBoundedFile(manifestPath.wstring(),
                                  detail::kMaximumManifestBytes,
                                  &manifestBytes, error) ||
        !detail::parseManifest(
            std::string_view(
                reinterpret_cast<const char *>(manifestBytes.data()),
                manifestBytes.size()),
            &manifest, error)) {
        discard();
        return false;
    }
    if (!DeleteFileW(manifestPath.c_str())) {
        setError(error, L"Kiki could not remove the package manifest from "
                        L"the installed root: " +
                            windowsError(GetLastError()));
        discard();
        return false;
    }
    if (progress && !progress(
            {97, L"Verifying installed Kiki ROM package", destination})) {
        setError(error, L"Kiki ROM package installation was cancelled.");
        discard();
        return false;
    }

    std::uint64_t files = 0;
    std::uint64_t directories = 0;
    std::uint64_t bytes = 0;
    if (!inventory(stage, &files, &directories, &bytes, error)) {
        discard();
        return false;
    }
    // The manifest's game_sha256 is only meaningful against a digested root.
    const inspect::RootReport root =
        inspect::inspectRoot(stage, inspect::InspectionDepth::Full);
    std::wstring mismatch;
    if (files != manifest.files) mismatch = L"File count differs.";
    else if (bytes != manifest.bytes) mismatch = L"Total file size differs.";
    else if (root.layoutStatus != "complete")
        mismatch = root.issues.empty() ? L"Game layout is incomplete." : wide(root.issues.front().message);
    else if (root.identity.gameId != manifest.gameId) mismatch = L"Game ID differs.";
    else if (!detail::versionsMatch(root.identity.version, manifest.version, native)) mismatch = L"Version differs.";
    else if (root.runtime.gameSha256 != manifest.gameSha256) mismatch = L"Game payload checksum differs.";
    if (!mismatch.empty()) {
        setError(error, L"The extracted files do not match the Kiki ROM package manifest. " +
                  mismatch + L" Nothing was installed.");
        discard();
        return false;
    }
    if (!MoveFileExW(stage.c_str(), destination.c_str(),
                     MOVEFILE_WRITE_THROUGH)) {
        setError(error, L"Kiki verified the ROM package but could not publish "
                        L"its destination: " +
                            windowsError(GetLastError()));
        discard();
        return false;
    }
    result->manifest = std::move(manifest);
    result->directories = directories;
    if (progress)
        progress({100, L"Kiki ROM package installed", destination});
    if (error) error->clear();
    return true;
}

}  // namespace kiki::native::rom_bundle
