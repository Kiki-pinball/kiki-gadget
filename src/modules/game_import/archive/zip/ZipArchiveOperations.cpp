#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "ZipDetail.h"

#include "../../filesystem/ext/Ext.h"

#include "../../../../platform/windows/PortableEnvironment.h"

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <set>
#include <utility>

namespace fs = std::filesystem;

namespace kiki::native::zip {

using namespace detail;

namespace {

bool createCaseSensitiveDestination(const std::wstring &path,
                                    std::wstring *error) {
    const std::wstring native = nativePath(path);
    if (!CreateDirectoryW(native.c_str(), nullptr)) {
        setError(error, L"Cannot create the case-sensitive ZIP destination: " +
                            windowsError(GetLastError()));
        return false;
    }
    HANDLE directory = CreateFileW(
        native.c_str(), FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    FILE_CASE_SENSITIVE_INFO sensitivity{FILE_CS_FLAG_CASE_SENSITIVE_DIR};
    const bool enabled = directory != INVALID_HANDLE_VALUE &&
        SetFileInformationByHandle(directory, FileCaseSensitiveInfo,
                                   &sensitivity, sizeof(sensitivity));
    const DWORD failure = enabled ? ERROR_SUCCESS : GetLastError();
    if (directory != INVALID_HANDLE_VALUE) CloseHandle(directory);
    if (enabled) return true;
    RemoveDirectoryW(native.c_str());
    setError(error, ext::caseSensitiveDestinationGuidance(failure, path));
    return false;
}

bool extractArchiveWithPathPolicy(
    const std::wstring &archivePath, const std::wstring &destination,
    std::uint64_t maximumExpandedBytes, bool caseSensitive,
    ArchiveResult *result, std::wstring *error,
    const ArchiveProgress &progress, const MemberStarted &started = {}) {
    const std::wstring nativeDestination = nativePath(destination);
    if (!result || destination.empty() || !maximumExpandedBytes ||
        GetFileAttributesW(nativeDestination.c_str()) !=
            INVALID_FILE_ATTRIBUTES) {
        setError(error,
                 L"The ZIP extraction destination must not already exist.");
        return false;
    }
    *result = {};
    Reader reader;
    std::vector<Member> members;
    if (!reader.open(archivePath, error) ||
        !readMembers(reader, &members, error))
        return false;
    std::set<std::wstring> seen;
    std::vector<std::pair<Member, std::wstring>> files;
    std::vector<std::wstring> directories;
    std::uint64_t total = 0;
    for (const Member &member : members) {
        bool directory = false;
        std::wstring output;
        if (!safeMemberPath(destination, member.name, &output, &directory,
                            error))
            return false;
        std::wstring identity = output;
        if (!caseSensitive)
            std::transform(identity.begin(), identity.end(), identity.begin(),
                           [](wchar_t character) {
                               return std::towlower(character);
                           });
        if (!seen.insert(identity).second) {
            setError(error, caseSensitive
                ? L"The ZIP contains a duplicate path."
                : L"The ZIP contains duplicate Windows paths.");
            return false;
        }
        if (member.flags & 1 ||
            (!directory && member.method != 0 && member.method != 8)) {
            setError(error, L"The ZIP uses encryption or an unsupported "
                            L"compression method.");
            return false;
        }
        if (directory) {
            directories.push_back(output);
            continue;
        }
        if (total > maximumExpandedBytes ||
            member.uncompressed > maximumExpandedBytes - total) {
            setError(error,
                     L"The ZIP expands beyond its configured safety limit.");
            return false;
        }
        total += member.uncompressed;
        files.emplace_back(member, output);
    }
    ULARGE_INTEGER available{};
    const std::wstring parent = directoryOf(destination);
    const std::wstring nativeParent = nativePath(parent);
    if (GetDiskFreeSpaceExW(nativeParent.c_str(), &available, nullptr,
                            nullptr) && total > available.QuadPart) {
        setError(error,
                 L"There is not enough free space to extract this ZIP.");
        return false;
    }
    if (caseSensitive) {
        if (!createCaseSensitiveDestination(destination, error)) return false;
    } else if (!createDirectoryTree(destination, error)) {
        return false;
    }
    bool ok = true;
    for (const std::wstring &directory : directories) {
        if (!createDirectoryTree(directory, error)) {
            ok = false;
            break;
        }
        ++result->directories;
    }
    for (const auto &[member, output] : files) {
        if (!ok) break;
        if (started) started(fs::path(output).filename().wstring(), result->bytes,
                             total, result->files, files.size());
        const std::wstring parentPath = fs::path(output).parent_path().wstring();
        if (!createDirectoryTree(parentPath, error) ||
            !extractMember(reader, member, output, error)) {
            ok = false;
            break;
        }
        ++result->files;
        result->bytes += member.uncompressed;
        if (progress &&
            !progress(result->bytes, total, result->files, files.size())) {
            setError(error, L"ZIP extraction was cancelled.");
            ok = false;
            break;
        }
    }
    if (!ok) {
        removeTree(destination);
        *result = {};
        return false;
    }
    if (error) error->clear();
    return true;
}

}  // namespace

bool inspectArchive(const std::wstring &archivePath,
                    std::vector<ArchiveMember> *members,
                    std::wstring *error) {
    if (!members) return false;
    members->clear();
    Reader reader;
    std::vector<Member> parsed;
    if (!reader.open(archivePath, error) ||
        !readMembers(reader, &parsed, error))
        return false;
    for (const Member &member : parsed) {
        bool directory = false;
        std::wstring ignored;
        if (!safeMemberPath(L"C:\\kiki-archive-root", member.name, &ignored,
                            &directory, error))
            return false;
        members->push_back({member.name, member.compressed,
                            member.uncompressed, directory,
                            (member.madeBy >> 8)==3 && ((member.external >> 16)&0170000)==0120000});
    }
    if (error) error->clear();
    return true;
}

bool extractArchive(const std::wstring &archivePath,
                    const std::wstring &destination,
                    std::uint64_t maximumExpandedBytes,
                    ArchiveResult *result, std::wstring *error,
                    const ArchiveProgress &progress) {
    return extractWithMemberProgress(archivePath, destination, maximumExpandedBytes,
                                     result, error, progress, {});
}

bool extractWithMemberProgress(const std::wstring &archivePath,
    const std::wstring &destination, std::uint64_t maximumExpandedBytes,
    ArchiveResult *result, std::wstring *error, const ArchiveProgress &progress,
    const MemberStarted &started) {
    return extractArchiveWithPathPolicy(
        archivePath, destination, maximumExpandedBytes, false, result, error,
        progress, started);
}

bool extractCaseSensitiveArchive(
    const std::wstring &archivePath, const std::wstring &destination,
    std::uint64_t maximumExpandedBytes, ArchiveResult *result,
    std::wstring *error, const ArchiveProgress &progress) {
    return extractArchiveWithPathPolicy(
        archivePath, destination, maximumExpandedBytes, true, result, error,
        progress);
}

bool removeExtractedTree(const std::wstring &path) {
    return path.empty() || removeTree(path);
}

}  // namespace kiki::native::zip
