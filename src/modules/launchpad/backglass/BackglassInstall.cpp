#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "BackglassInstall.h"
#include "MediaCatalog.h"
#include "modules/vpx/companion_files/CompanionFiles.h"

#include "modules/game_import/archive/zip/Zip.h"
#include "modules/game_import/archive/rar/Rar.h"
#include "modules/game_import/archive/sevenzip/SevenZip.h"
#include "modules/updates/installation/FrontendMaintenance.h"
#include "platform/windows/PortableEnvironment.h"

#include <windows.h>

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;

namespace kiki::native::backglass {
namespace {

void setError(std::wstring *error, const std::wstring &message) {
    if (error) *error = message;
}

bool hasExtension(std::wstring_view path, std::wstring_view extension) {
    if (path.size() < extension.size()) return false;
    const std::wstring_view tail = path.substr(path.size() - extension.size());
    for (std::size_t index = 0; index < extension.size(); ++index)
        if (std::towlower(tail[index]) != std::towlower(extension[index]))
            return false;
    return true;
}

bool memberIsBackglass(const std::string &name) {
    if (name.empty() || name.back() == '/') return false;
    const std::wstring wideName = wide(name);
    /* Mac archive metadata folders hold resource forks, not backglasses. */
    if (wideName.find(L"__MACOSX/") != std::wstring::npos) return false;
    return hasExtension(wideName, L".directb2s");
}

bool readLeadingBytes(const std::wstring &path, std::string *bytes) {
    std::ifstream input(fs::path(path), std::ios::binary);
    if (!input) return false;
    bytes->resize(4096);
    input.read(bytes->data(), static_cast<std::streamsize>(bytes->size()));
    bytes->resize(static_cast<std::size_t>(std::max<std::streamsize>(
        0, input.gcount())));
    return true;
}

/* The staged file becomes the backglass only through one rename, so a
 * failed extraction or copy never replaces a working file. */
bool activateStaged(const std::wstring &staged, const std::wstring &destination,
                    std::wstring *error) {
    std::string leading;
    if (!readLeadingBytes(staged, &leading) || !looksLikeDirectB2s(leading)) {
        DeleteFileW(staged.c_str());
        setError(error, L"The file is not a directB2S backglass.");
        return false;
    }
    if (!MoveFileExW(staged.c_str(), destination.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        const DWORD code = GetLastError();
        DeleteFileW(staged.c_str());
        setError(error, L"Cannot place the backglass beside the table: " +
                            windowsError(code));
        return false;
    }
    return true;
}

}  // namespace

std::wstring backglassDownloadExtension(const std::string &leadingBytes,
                                         const std::wstring &serverFileName) {
    if (leadingBytes.compare(0, 7, "Rar!\x1a\x07\x00", 7) == 0 ||
        leadingBytes.compare(0, 8, "Rar!\x1a\x07\x01\x00", 8) == 0)
        return L".rar";
    if (leadingBytes.compare(0, 6, "7z\xBC\xAF\x27\x1C", 6) == 0)
        return L".7z";
    if (leadingBytes.compare(0, 4, "PK\x03\x04", 4) == 0 ||
        leadingBytes.compare(0, 4, "PK\x05\x06", 4) == 0)
        return L".zip";
    if (looksLikeDirectB2s(leadingBytes)) return L".directb2s";
    if (hasExtension(serverFileName, L".rar")) return L".rar";
    if (hasExtension(serverFileName, L".zip")) return L".zip";
    if (hasExtension(serverFileName, L".7z")) return L".7z";
    return L".directb2s";
}

std::wstring backglassPathFor(const std::wstring &tablePath, bool folderNamed) {
    return companion_files::destination(tablePath, companion_files::Kind::Backglass,
        folderNamed ? companion_files::Mode::Shared : companion_files::Mode::PerTable).wstring();
}

std::wstring sidecarIniPathFor(const std::wstring &tablePath) {
    return companion_files::destination(tablePath, companion_files::Kind::Ini).wstring();
}

bool backglassInstalled(const std::wstring &tablePath,
                        std::wstring *installedPath) {
    const std::wstring path = backglassPathFor(tablePath);
    if (path.empty() || !regularFile(path)) return false;
    if (installedPath) *installedPath = path;
    return true;
}

bool looksLikeDirectB2s(const std::string &leadingBytes) {
    /* Every directB2S is an XML document whose root is DirectB2SData; the
     * check tolerates a BOM and an XML declaration ahead of it. */
    return leadingBytes.find("DirectB2SData") != std::string::npos &&
           leadingBytes.find('<') != std::string::npos;
}

bool listBackglassMembers(const std::wstring &archivePath,
                          std::vector<std::string> *members,
                          std::wstring *error) {
    if (!members) return false;
    members->clear();
    std::vector<zip::ArchiveMember> archive;
    const bool inspected = hasExtension(archivePath, L".rar")
        ? rar::inspectArchive(archivePath, &archive, error)
        : hasExtension(archivePath, L".7z")
            ? sevenzip::inspectArchive(archivePath, &archive, error)
            : zip::inspectArchive(archivePath, &archive, error);
    if (!inspected) return false;
    for (const zip::ArchiveMember &member : archive)
        if (!member.directory && memberIsBackglass(member.name))
            members->push_back(member.name);
    if (error) error->clear();
    return true;
}

InstallOutcome installBackglass(const std::wstring &sourcePath,
                                const std::wstring &tablePath,
                                const InstallOptions &options,
                                std::wstring *installedPath,
                                std::vector<std::string> *memberChoices,
                                std::wstring *error) {
    if (installedPath) installedPath->clear();
    if (memberChoices) memberChoices->clear();
    if (sourcePath.empty() || tablePath.empty() || !regularFile(sourcePath)) {
        setError(error, L"The backglass source file is missing.");
        return InstallOutcome::Failed;
    }
    if (!regularFile(tablePath)) {
        setError(error, L"The table file is missing: " + tablePath);
        return InstallOutcome::Failed;
    }
    const std::wstring destination = backglassPathFor(tablePath, options.folderNamed);
    if (regularFile(destination) && !options.overwrite) {
        if (installedPath) *installedPath = destination;
        setError(error, L"A backglass is already installed for this table.");
        return InstallOutcome::DestinationExists;
    }
    const bool isRar = hasExtension(sourcePath, L".rar");
    const bool isSevenZip = hasExtension(sourcePath, L".7z");
    const bool archive = isRar || isSevenZip || hasExtension(sourcePath, L".zip");
    if (!archive && !hasExtension(sourcePath, L".directb2s")) {
        setError(error, L"Choose a .directb2s file or a ZIP, RAR or 7z that contains one.");
        return InstallOutcome::Failed;
    }
    const std::wstring staged = destination + L".kiki-install.tmp";
    DeleteFileW(staged.c_str());
    if (archive) {
        std::vector<std::string> members;
        if (!listBackglassMembers(sourcePath, &members, error))
            return InstallOutcome::Failed;
        std::string chosen = options.archiveMember;
        if (chosen.empty()) {
            if (members.empty()) {
                setError(error, L"The archive contains no directB2S backglass.");
                return InstallOutcome::Failed;
            }
            if (members.size() > 1) {
                if (memberChoices) *memberChoices = members;
                setError(error, L"The archive contains several backglasses.");
                return InstallOutcome::ChooseMember;
            }
            chosen = members.front();
        } else if (std::find(members.begin(), members.end(), chosen) ==
                   members.end()) {
            setError(error, L"The chosen archive member is not a backglass.");
            return InstallOutcome::Failed;
        }
        const bool extracted = isRar
            ? rar::extractNamedMember(sourcePath, chosen, staged, error)
            : isSevenZip
                ? sevenzip::extractNamedMember(sourcePath, chosen, staged, error)
                : zip::extractNamedMember(sourcePath, chosen, staged, error);
        if (!extracted)
            return InstallOutcome::Failed;
    } else if (!CopyFileW(sourcePath.c_str(), staged.c_str(), TRUE)) {
        setError(error, L"Cannot copy the backglass: " +
                            windowsError(GetLastError()));
        return InstallOutcome::Failed;
    }
    if (!activateStaged(staged, destination, error))
        return InstallOutcome::Failed;
    if (installedPath) *installedPath = destination;
    if (!enableB2sPlugin(tablePath, error, options.folderNamed)) return InstallOutcome::Failed;
    if (!recordBackglassSource(tablePath, destination, options.source, error)) return InstallOutcome::Failed;
    if (error) error->clear();
    return InstallOutcome::Installed;
}

bool enableB2sPlugin(const std::wstring &tablePath, std::wstring *error, bool folderNamed) {
    const std::wstring ini = companion_files::destination(tablePath, companion_files::Kind::Ini,
        folderNamed ? companion_files::Mode::Shared : companion_files::Mode::PerTable).wstring();
    if (ini.empty()) {
        setError(error, L"The table path is empty.");
        return false;
    }
    if (!regularFile(ini)) {
        /* setIniBoolean edits in place and refuses a missing file; an empty
         * sidecar lets it append the section like any other addition. */
        HANDLE created = CreateFileW(ini.c_str(), GENERIC_WRITE, 0, nullptr,
                                     CREATE_NEW, FILE_ATTRIBUTE_NORMAL,
                                     nullptr);
        if (created == INVALID_HANDLE_VALUE) {
            setError(error, L"Cannot create the table settings file: " +
                                windowsError(GetLastError()));
            return false;
        }
        CloseHandle(created);
    }
    return maintenance::setIniBoolean(ini, "Plugin.B2S", "Enable", true,
                                      error);
}

bool removeBackglass(const std::wstring &tablePath, std::wstring *error) {
    if (!media_installation::migrateLegacySources(tablePath, error)) return false;
    const std::wstring path = backglassPathFor(tablePath);
    if (path.empty() || !regularFile(path)) {
        setError(error, L"No backglass is installed for this table.");
        return false;
    }
    if (!DeleteFileW(path.c_str())) {
        setError(error, L"Cannot remove the backglass: " +
                            windowsError(GetLastError()));
        return false;
    }
    return media_installation::catalog().forget(path, error);
}

}  // namespace kiki::native::backglass
