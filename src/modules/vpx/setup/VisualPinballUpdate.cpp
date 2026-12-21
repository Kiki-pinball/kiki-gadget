#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "VisualPinballUpdate.h"

#include "../../updates/download/Download.h"
#include "../../../core/SignedUpdateContract.h"
#include "../../../platform/windows/PortableEnvironment.h"

#include <windows.h>

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <cstring>
#include <string_view>

namespace fs = std::filesystem;

namespace kiki::native::visual_pinball_update {
namespace {

constexpr std::uint64_t kMaximumArchiveBytes = 512ULL * 1024ULL * 1024ULL;
constexpr std::uint64_t kMaximumExpandedBytes = 2ULL * 1024ULL * 1024ULL * 1024ULL;

void setError(std::wstring *error, const std::wstring &message) {
    if (error) *error = message;
}

void report(const Status &status, const std::wstring &message) {
    if (status) status(message);
}

bool cancelled(const std::atomic_bool *cancel) {
    return cancel && cancel->load();
}

std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char character) {
                       return character >= 'A' && character <= 'Z'
                           ? static_cast<char>(character - 'A' + 'a')
                           : static_cast<char>(character);
                   });
    std::replace(value.begin(), value.end(), '\\', '/');
    return value;
}

std::vector<std::uint64_t> standaloneVersion(const std::wstring &executable) {
    struct File {
        HANDLE value = INVALID_HANDLE_VALUE;
        ~File() { if (value != INVALID_HANDLE_VALUE) CloseHandle(value); }
    } file{CreateFileW(executable.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr)};
    if (file.value == INVALID_HANDLE_VALUE) return {};
    LARGE_INTEGER length{};
    if (!GetFileSizeEx(file.value, &length) || length.QuadPart < static_cast<LONGLONG>(sizeof(IMAGE_DOS_HEADER))) return {};
    auto read = [&](std::uint64_t offset, void *target, DWORD count) {
        if (offset > static_cast<std::uint64_t>(length.QuadPart) ||
            count > static_cast<std::uint64_t>(length.QuadPart) - offset) return false;
        LARGE_INTEGER position{}; position.QuadPart = static_cast<LONGLONG>(offset);
        DWORD received = 0;
        return SetFilePointerEx(file.value, position, nullptr, FILE_BEGIN) &&
            ReadFile(file.value, target, count, &received, nullptr) && received == count;
    };
    IMAGE_DOS_HEADER dos{};
    if (!read(0, &dos, sizeof(dos)) || dos.e_magic != IMAGE_DOS_SIGNATURE ||
        dos.e_lfanew < static_cast<LONG>(sizeof(dos)) || dos.e_lfanew > 1024 * 1024) return {};
    IMAGE_NT_HEADERS64 nt{};
    if (!read(dos.e_lfanew, &nt, sizeof(nt)) || nt.Signature != IMAGE_NT_SIGNATURE ||
        nt.FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
        nt.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC ||
        nt.FileHeader.SizeOfOptionalHeader < sizeof(IMAGE_OPTIONAL_HEADER64) ||
        !nt.FileHeader.NumberOfSections || nt.FileHeader.NumberOfSections > 96) return {};
    const auto sectionsOffset = static_cast<std::uint64_t>(dos.e_lfanew) + sizeof(DWORD) +
        sizeof(IMAGE_FILE_HEADER) + nt.FileHeader.SizeOfOptionalHeader;
    std::vector<std::uint64_t> found;
    for (unsigned sectionIndex = 0; sectionIndex < nt.FileHeader.NumberOfSections; ++sectionIndex) {
        IMAGE_SECTION_HEADER section{};
        if (!read(sectionsOffset + sectionIndex * sizeof(section), &section, sizeof(section))) return {};
        if (std::memcmp(section.Name, ".rdata\0\0", IMAGE_SIZEOF_SHORT_NAME) != 0) continue;
        if (!(section.Characteristics & IMAGE_SCN_MEM_READ) ||
            (section.Characteristics & (IMAGE_SCN_MEM_WRITE | IMAGE_SCN_MEM_EXECUTE)) ||
            !section.SizeOfRawData || section.SizeOfRawData > 32 * 1024 * 1024) return {};
        std::string data(section.SizeOfRawData, '\0');
        if (!read(section.PointerToRawData, data.data(), section.SizeOfRawData)) return {};
        std::size_t position = 0;
        while ((position = data.find('v', position)) != std::string::npos) {
            const auto start = position++;
            if (start && data[start - 1] != '\0') continue;
            const auto end = data.find('\0', start);
            if (end == std::string::npos || end - start > 160) continue;
            const auto version = buildBannerVersion(std::string_view(data).substr(start, end - start));
            if (version.empty()) continue;
            if (!found.empty() && found != version) return {};
            found = version;
        }
    }
    return found;
}

}  // namespace

bool existingInstallationRoot(const std::wstring &selectedExecutable,
                              std::wstring *root, std::wstring *error) {
    if (root) root->clear();
    if (!root || selectedExecutable.empty() ||
        !fs::path(selectedExecutable).is_absolute() ||
        !regularFile(selectedExecutable)) {
        setError(error,
                 L"The selected Visual Pinball executable is unavailable:\r\n" +
                     (selectedExecutable.empty() ? L"No executable selected."
                                                 : selectedExecutable) +
                     L"\r\n\r\nConnect its drive or use Change VPinballX_BGFX64.exe to select your installation, then check for updates again.");
        return false;
    }
    *root = fs::path(selectedExecutable).parent_path().wstring();
    if (error) error->clear();
    return true;
}

std::vector<std::uint64_t> installedVersion(const std::wstring &executable) {
    if (executable.empty()) return {};
    DWORD ignored = 0;
    const DWORD size = GetFileVersionInfoSizeW(executable.c_str(), &ignored);
    if (!size) return standaloneVersion(executable);
    std::vector<BYTE> bytes(size);
    if (!GetFileVersionInfoW(executable.c_str(), 0, size, bytes.data()))
        return {};
    VS_FIXEDFILEINFO *info = nullptr;
    UINT infoSize = 0;
    if (!VerQueryValueW(bytes.data(), L"\\",
                        reinterpret_cast<void **>(&info), &infoSize) ||
        !info || infoSize < sizeof(*info))
        return {};
    const std::uint64_t major = HIWORD(info->dwProductVersionMS);
    const std::uint64_t minor = LOWORD(info->dwProductVersionMS);
    const std::uint64_t patch = HIWORD(info->dwProductVersionLS);
    const std::uint64_t build = LOWORD(info->dwProductVersionLS);
    return {major, minor, patch, build};
}

bool installedRevision(const std::wstring &executable, std::uint64_t *revision,
                       std::wstring *versionText) {
    const auto version = installedVersion(executable);
    const bool supported = isSupportedVersion(version);
    if (revision) *revision = supported ? version[3] : 0;
    if (versionText) {
        versionText->clear();
        for (auto part : version) {
            if (!versionText->empty()) *versionText += L".";
            *versionText += std::to_wstring(part);
        }
    }
    return supported;
}

std::wstring installationVersionProblem(const std::wstring &executable) {
    std::wstring detected;
    if (installedRevision(executable, nullptr, &detected)) return {};
    if (!regularFile(executable))
        return L"The selected VPX executable is unavailable. Choose it again.  -  " + executable;
    if (detected.empty())
        return L"Kiki could not identify this Visual Pinball version. Select VPinballX_BGFX64.exe from a complete Windows x64 BGFX installation.  -  " + executable;
    return L"The selected Visual Pinball version is " + detected +
        L". Kiki requires 10.9. Use Guided Setup to upgrade or choose a 10.9 executable.  -  " + executable;
}

RevisionComparison compareVersion(
    const std::vector<std::uint64_t> &installed,
    const drive_artifact::Candidate &offered) {
    if (installed.size() != 4 || !isSupportedVersion(offered.version))
        return RevisionComparison::Unknown;
    if (installed < offered.version)
        return RevisionComparison::Older;
    if (installed > offered.version)
        return RevisionComparison::Newer;
    return RevisionComparison::Current;
}

bool validateArchive(const std::vector<zip::ArchiveMember> &members,
                     std::wstring *error) {
    bool executable = false, blankTable = false, freeImage = false, sdl = false;
    bool templateManifest = false, templateTable = false, templateScript = false;
    for (const auto &member : members) {
        const std::string name = lower(member.name);
        // A host-only update must never replace the separately selected Kiki package.
        if (!member.directory && (name == "plugins/kiki" || name.rfind("plugins/kiki/",0) == 0)) {
            setError(error, L"This Visual Pinball archive includes Kiki plugin files. Choose a host-only distribution.");
            return false;
        }
        executable |= !member.directory && name == "vpinballx_bgfx64.exe";
        blankTable |= !member.directory && name == "assets/blanktable.vpx";
        templateManifest |= !member.directory && name == "assets/blanktable.vpz/manifest.json";
        templateTable |= !member.directory && name == "assets/blanktable.vpz/table.json";
        templateScript |= !member.directory && name == "assets/blanktable.vpz/script.vbs";
        freeImage |= !member.directory && name == "freeimage64.dll";
        sdl |= !member.directory && name == "sdl364.dll";
    }
    blankTable |= templateManifest && templateTable && templateScript;
    std::wstring missing;
    if (!executable) missing += L"\r\n - VPinballX_BGFX64.exe";
    if (!blankTable) {
        missing += L"\r\n - assets/blankTable.vpx, or a complete assets/blankTable.vpz template";
        if (!templateManifest) missing += L"\r\n   VPZ: manifest.json is absent";
        if (!templateTable) missing += L"\r\n   VPZ: table.json is absent";
        if (!templateScript) missing += L"\r\n   VPZ: script.vbs is absent";
    }
    if (!freeImage) missing += L"\r\n - freeimage64.dll";
    if (!sdl) missing += L"\r\n - SDL364.dll";
    if (!missing.empty()) {
        setError(error, L"The Visual Pinball archive is incomplete. Missing files:" + missing +
            L"\r\n\r\nUse the complete Windows x64 BGFX distribution. No installation files were changed.");
        return false;
    }
    if (error) error->clear();
    return true;
}

std::wstring installationFolderName(
    const drive_artifact::Candidate &candidate) {
    if (!isSupportedVersion(candidate.version) ||
        drive_artifact::visualPinballVersion(utf8(candidate.fileName)) != candidate.version)
        return {};
    return L"VPinballX-10.9." + std::to_wstring(candidate.version[2]);
}

std::wstring proposedInstallationFolder(
    const drive_artifact::Candidate &candidate, const std::wstring &driveRoot) {
    const std::wstring folderName = installationFolderName(candidate);
    if (folderName.empty() || driveRoot.empty()) return {};
    return (fs::path(driveRoot) / folderName).wstring();
}

namespace {

std::wstring trimmedPath(std::wstring value) {
    while (!value.empty() && iswspace(value.front())) value.erase(value.begin());
    while (!value.empty() && iswspace(value.back())) value.pop_back();
    return value;
}

// "C:\\Games\\" and "C:\\Games" name the same folder.
fs::path normalizedFolder(const std::wstring &folder) {
    fs::path path = fs::path(trimmedPath(folder)).lexically_normal();
    if (path.filename().empty() && path.has_parent_path())
        path = path.parent_path();
    return path;
}

// Keep backups on the destination volume. Replacement is a single rename,
// so a copy failure cannot truncate a live file. Only undo published files.
class InstallationChanges {
    struct Change { fs::path file, original; };
    fs::path backup_;
    std::vector<Change> published_;
    std::vector<fs::path> directories_;
    bool committed_ = false;
public:
    bool begin(const fs::path &root, std::size_t count, std::wstring *error) {
        published_.reserve(count);
        const auto directory = root / (L".kiki-vpx-rollback-" +
            std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
        if (!CreateDirectoryW(directory.c_str(), nullptr)) {
            setError(error, L"Cannot reserve a rollback folder in " + root.wstring());
            return false;
        }
        backup_ = directory;
        return true;
    }

    bool publish(const fs::path &source, const fs::path &relative,
                 const fs::path &root, std::error_code &ec) {
        const auto destination = root / relative;
        auto directory = root;
        for (const auto &part : relative.parent_path()) {
            directory /= part;
            if (fs::create_directory(directory, ec)) directories_.push_back(directory);
            if (ec) return false;
        }
        const bool existing = fs::exists(destination, ec);
        if (ec) return false;
        Change change{destination, {}};
        if (existing) {
            change.original = backup_ / L"original" / relative;
            fs::create_directories(change.original.parent_path(), ec);
            if (ec || !fs::copy_file(destination, change.original, ec)) return false;
        }
        const auto pending = backup_ / L"pending";
        if (!fs::copy_file(source, pending, ec)) return false;
        if (!MoveFileExW(pending.c_str(), destination.c_str(),
                         MOVEFILE_WRITE_THROUGH | (existing ? MOVEFILE_REPLACE_EXISTING : 0))) {
            ec = std::error_code(static_cast<int>(GetLastError()), std::system_category());
            return false;
        }
        published_.push_back(std::move(change));
        return true;
    }

    bool rollback(std::wstring *error) {
        bool restored = true;
        for (auto it = published_.rbegin(); it != published_.rend(); ++it) {
            if (it->original.empty()) {
                if (!DeleteFileW(it->file.c_str()) && GetLastError() != ERROR_FILE_NOT_FOUND)
                    restored = false;
            } else if (!MoveFileExW(it->original.c_str(), it->file.c_str(),
                                    MOVEFILE_WRITE_THROUGH | MOVEFILE_REPLACE_EXISTING)) {
                restored = false;
            }
        }
        for (auto it = directories_.rbegin(); it != directories_.rend(); ++it)
            RemoveDirectoryW(it->c_str()); // Never remove unrelated contents.
        if (restored) zip::removeExtractedTree(backup_.wstring());
        else if (error) *error += L" Recovery is incomplete. Retained rollback folder: " + backup_.wstring();
        backup_.clear();
        return restored;
    }

    void commit() {
        committed_ = true;
        zip::removeExtractedTree(backup_.wstring());
    }

    ~InstallationChanges() {
        if (!committed_ && !backup_.empty()) rollback(nullptr);
    }
};

}  // namespace

std::wstring newInstallationFolderProblem(
    const std::wstring &folder, const drive_artifact::Candidate &) {
    constexpr wchar_t example[] = L"C:\\VPinballX-10.9.0";
    const fs::path path = normalizedFolder(folder);
    if (path.empty())
        return L"Enter a full path for the new Visual Pinball folder, for example " +
               std::wstring(example) + L".";
    if (!path.is_absolute() || path.root_name().empty())
        return L"Use a full path that starts with a drive letter, for example " +
               std::wstring(example) + L".";
    if (path.relative_path().empty())
        return L"Add a folder name after the drive, for example " +
               std::wstring(example) + L".";
    for (const fs::path &part : path.relative_path()) {
        const std::wstring text = part.wstring();
        if (text.find_first_of(L"<>:\"|?*") != std::wstring::npos ||
            text.find_first_of(L"\t\r\n") != std::wstring::npos)
            return L"A folder name cannot contain < > : \" | ? * characters:\r\n" +
                   text;
    }
    std::error_code failure;
    if (fs::is_regular_file(path, failure))
        return L"A file already uses that name. Choose a folder name:\r\n" +
               path.wstring();
    return {};
}

static constexpr char kHostSha256[] =
    "bd078e4e521caf45343747c940f2b003a9378ebe70f330904987cadacdfc1430";
static_assert(std::size(kHostCommit) == 41 && std::size(kHostSha256) == 65);
static_assert(kHostBytes <= kMaximumArchiveBytes);

drive_artifact::Candidate publicHost() {
    const auto name = L"VPinballX-" + buildName() + L"-windows-x64-Release.zip";
    const auto version = drive_artifact::visualPinballVersion(utf8(name));
    return {hostUrl(name), name, kRelease + L"." + kRevision, version};
}

bool obtainArchive(const drive_artifact::Candidate &candidate,
                   const std::wstring &updateDirectory,
                   const Status &status,
                   const std::atomic_bool *cancel,
                   std::wstring *archive,
                   std::wstring *error,
                   const OnProgress &onProgress) {
    if (archive) archive->clear();
    const auto host = publicHost();
    if (!archive || updateDirectory.empty() || !isSupportedVersion(host.version) ||
        candidate.fileName != host.fileName || candidate.version != host.version ||
        candidate.fileId != host.fileId || candidate.versionLabel != host.versionLabel) {
        setError(error, L"The requested download does not match the pinned Visual Pinball release.");
        return false;
    }
    if (error) error->clear();
    if (cancelled(cancel)) {
        setError(error, L"The Visual Pinball update was cancelled.");
        return false;
    }
    const fs::path cache = fs::path(updateDirectory) / L"vpx-distributions";
    std::error_code failure;
    fs::create_directories(cache, failure);
    if (failure) {
        setError(error, L"Cannot create the Visual Pinball download cache.");
        return false;
    }
    const fs::path destination = cache / candidate.fileName;
    const auto usable = [&]() {
        std::vector<zip::ArchiveMember> members;
        std::string digest;
        return regularFile(destination.wstring()) &&
               fs::file_size(destination, failure) == kHostBytes &&
               update::sha256File(destination.wstring(), &digest, nullptr) && digest == kHostSha256 &&
               zip::inspectArchive(destination.wstring(), &members, nullptr) &&
               validateArchive(members, nullptr);
    };
    if (usable()) {
        if (onProgress) onProgress({Progress::Stage::Verify, kHostBytes, kHostBytes, 0, 0, host.fileName});
        report(status, L"Using the validated " + candidate.fileName + L" download.");
        *archive = destination.wstring();
        return true;
    }
    if (fs::exists(destination, failure)) fs::remove(destination, failure);
    report(status, L"Downloading Visual Pinball " + host.versionLabel + L" from GitHub...");
    if (onProgress) onProgress({Progress::Stage::Download, 0, kHostBytes, 0, 0, host.fileName});
    std::uint64_t lastMegabytes = static_cast<std::uint64_t>(-1);
    const auto progress = [&](std::uint64_t bytes) {
        if (cancelled(cancel)) return false;
        if (onProgress) onProgress({Progress::Stage::Download, bytes, kHostBytes, 0, 0, host.fileName});
        const std::uint64_t megabytes = bytes / (1024ULL * 1024ULL);
        if (megabytes != lastMegabytes) {
            lastMegabytes = megabytes;
            report(status, L"Downloading Visual Pinball \u00b7 " +
                           std::to_wstring(megabytes) + L" MB");
        }
        return true;
    };
    if (!downloadVerifiedFile(host.fileId, destination.wstring(), kHostBytes,
                              kHostSha256, error, progress))
        return false;
    std::vector<zip::ArchiveMember> members;
    if (onProgress) onProgress({Progress::Stage::Verify, kHostBytes, kHostBytes, 0, 0, host.fileName});
    report(status, L"Validating the Visual Pinball package...");
    if (!zip::inspectArchive(destination.wstring(), &members, error) ||
        !validateArchive(members, error)) {
        if (error) *error = candidate.fileName + L":\r\n" + *error;
        fs::remove(destination, failure);
        return false;
    }
    *archive = destination.wstring();
    return true;
}

namespace {

bool installStaged(const std::wstring &archive,
                         const drive_artifact::Candidate &candidate,
                         const std::wstring &installationRoot,
                         const std::wstring &stagingParent,
                         const Status &status,
                         const std::atomic_bool *cancel,
                         std::wstring *installedExecutable,
                         bool *created, std::wstring *error,
                         bool overwriteConfirmed, const OnProgress &onProgress) {
    if (installedExecutable) installedExecutable->clear();
    if (!installedExecutable || stagingParent.empty()) {
        setError(error,
                 L"Choose an existing Visual Pinball folder to update in place.");
        return false;
    }
    if (cancelled(cancel)) {
        setError(error, L"The Visual Pinball update was cancelled.");
        return false;
    }
    // Each extraction owns an absent staging path, never the user's folder.
    const fs::path staging = fs::path(stagingParent) /
        (L"vpx-staging-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
         std::to_wstring(GetTickCount64()));
    report(status, L"Unpacking the Visual Pinball package...");
    if (onProgress) onProgress({Progress::Stage::Unpack, 0, 0, 0, 0, candidate.fileName});
    unsigned lastPercent = 101;
    std::wstring currentMember;
    const auto progress = [&](std::uint64_t bytes, std::uint64_t total,
                              std::uint64_t files, std::uint64_t fileCount) {
        if (cancelled(cancel)) return false;
        if (onProgress) onProgress({Progress::Stage::Unpack, bytes, total, files, fileCount, currentMember});
        const unsigned percent = total
            ? static_cast<unsigned>(bytes * 100 / total) : 100;
        if (percent != lastPercent) {
            lastPercent = percent;
            report(status, L"Unpacking Visual Pinball \u00b7 " +
                           std::to_wstring(percent) + L"%");
        }
        return true;
    };
    zip::ArchiveResult extracted;
    if (!zip::extractWithMemberProgress(archive, staging.wstring(),
                             kMaximumExpandedBytes, &extracted, error,
                             progress, [&](const std::wstring &name, auto bytes, auto total, auto files, auto count) {
                                 currentMember=name;
                                 if (onProgress) onProgress({Progress::Stage::Unpack,bytes,total,files,count,name});
                             })) {
        return false;
    }
    const fs::path stagedExecutable = staging / L"VPinballX_BGFX64.exe";
    if (compareVersion(installedVersion(stagedExecutable.wstring()), candidate) != RevisionComparison::Current) {
        zip::removeExtractedTree(staging.wstring());
        setError(error,
                 L"The extracted Visual Pinball executable does not match the selected release revision.");
        return false;
    }
    std::error_code failure;
    std::vector<fs::path> files;
    for (fs::recursive_directory_iterator it(staging, failure), end;
         !failure && it != end; it.increment(failure))
        if (it->is_regular_file(failure)) files.push_back(it->path());
    if (failure || files.empty()) {
        zip::removeExtractedTree(staging.wstring());
        setError(error,
                 L"The unpacked Visual Pinball package could not be enumerated.");
        return false;
    }
    /* The executable moves to the end: every support file lands first. */
    std::stable_partition(files.begin(), files.end(),
                          [&](const fs::path &file) {
                              return file != stagedExecutable;
                          });
    const fs::path root(installationRoot);
    const bool existedBefore = fs::exists(root, failure);
    if (failure || (existedBefore && !overwriteConfirmed)) {
        zip::removeExtractedTree(staging.wstring());
        setError(error, L"The installation folder already exists. Confirm replacing matching files and try again:\r\n" + root.wstring());
        return false;
    }
    if (cancelled(cancel)) {
        zip::removeExtractedTree(staging.wstring());
        setError(error, L"The Visual Pinball update was cancelled.");
        return false;
    }
    if (!existedBefore) {
        fs::create_directories(root.parent_path(), failure);
        if (!failure) fs::rename(staging, root, failure);
        if (failure) {
            zip::removeExtractedTree(staging.wstring());
            setError(error, L"Cannot install Visual Pinball into " + root.wstring() + L": " + wide(failure.message()));
            return false;
        }
        if (created) *created = true;
        *installedExecutable = (root / L"VPinballX_BGFX64.exe").wstring();
        if (error) error->clear();
        return true;
    }
    report(status, L"Copying Visual Pinball over " +
                       root.wstring() + L"...");
    InstallationChanges changes;
    if (!changes.begin(root, files.size(), error)) {
        zip::removeExtractedTree(staging.wstring());
        return false;
    }
    const auto abortInstall = [&](const std::wstring &message) {
        setError(error, message);
        changes.rollback(error);
        zip::removeExtractedTree(staging.wstring());
        return false;
    };
    std::size_t copied = 0;
    lastPercent = 101;
    for (const fs::path &source : files) {
        if (cancelled(cancel)) return abortInstall(L"The Visual Pinball update was cancelled.");
        const fs::path relative = source.lexically_relative(staging);
        if (!changes.publish(source, relative, root, failure))
            return abortInstall(L"Cannot replace " + (root / relative).wstring() +
                L". Windows error " + std::to_wstring(failure.value()) + L": " + wide(failure.message()) +
                L". Close Visual Pinball and try again.");
        ++copied;
        if (onProgress) onProgress({Progress::Stage::Copy, 0, 0, copied, files.size(), relative.wstring()});
        const unsigned percent =
            static_cast<unsigned>(copied * 100 / files.size());
        if (percent != lastPercent) {
            lastPercent = percent;
            report(status, L"Copying Visual Pinball \u00b7 " +
                           std::to_wstring(percent) + L"%");
        }
    }
    if (cancelled(cancel)) return abortInstall(L"The Visual Pinball update was cancelled.");
    changes.commit();
    zip::removeExtractedTree(staging.wstring());
    *installedExecutable = (root / L"VPinballX_BGFX64.exe").wstring();
    if (error) error->clear();
    return true;
}

}  // namespace

bool installIntoNewDirectory(const std::wstring &archive,
                             const drive_artifact::Candidate &candidate,
                             const std::wstring &destinationDirectory,
                             const Status &status,
                             const std::atomic_bool *cancel,
                             std::wstring *installedExecutable,
                             bool *created,
                             std::wstring *error,
                             bool overwriteConfirmed, const OnProgress &onProgress) {
    if (installedExecutable) installedExecutable->clear();
    if (created) *created = false;
    if (!installedExecutable || installationFolderName(candidate).empty()) {
        setError(error, L"The Visual Pinball installation request is incomplete.");
        return false;
    }
    const std::wstring problem =
        newInstallationFolderProblem(destinationDirectory, candidate);
    if (!problem.empty()) {
        setError(error, problem);
        return false;
    }
    const fs::path destination = normalizedFolder(destinationDirectory);
    if (!overwriteConfirmed && directoryExists(destination.wstring())) {
        setError(error, L"The installation folder already exists. Confirm replacing matching files and try again:\r\n" + destination.wstring());
        return false;
    }
    // A current executable alone cannot establish that support files are complete.
    if (cancelled(cancel)) {
        setError(error, L"The Visual Pinball update was cancelled.");
        return false;
    }
    const fs::path stagingParent = destination.parent_path();
    std::error_code failure;
    fs::create_directories(stagingParent, failure);
    if (failure) {
        setError(error, L"Cannot create the parent folder: " + stagingParent.wstring());
        return false;
    }
    if (!installStaged(archive, candidate, destination.wstring(),
                       stagingParent.wstring(), status, cancel,
                       installedExecutable, created, error, overwriteConfirmed, onProgress))
        return false;
    return true;
}

bool installOverExisting(const std::wstring &archive,
                         const drive_artifact::Candidate &candidate,
                         const std::wstring &installationRoot,
                         const std::wstring &stagingParent,
                         const Status &status,
                         const std::atomic_bool *cancel,
                         std::wstring *installedExecutable,
                         std::wstring *error, const OnProgress &onProgress) {
    if (installedExecutable) installedExecutable->clear();
    if (!directoryExists(installationRoot)) {
        setError(error, L"Choose an existing Visual Pinball folder to update in place.");
        return false;
    }
    return installStaged(archive, candidate, installationRoot, stagingParent,
                         status, cancel, installedExecutable, nullptr, error, true, onProgress);
}

}  // namespace kiki::native::visual_pinball_update
