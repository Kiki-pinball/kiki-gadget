#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "TopperMedia.h"
#include "MediaCatalog.h"

#include "modules/updates/installation/FrontendMaintenance.h"
#include "modules/vpx/companion_files/CompanionFiles.h"
#include "platform/windows/PortableEnvironment.h"

#include <windows.h>
#include <filesystem>
#include <cwchar>
#include <fstream>
#include <vector>
#include <algorithm>

namespace kiki::native::backglass::topper_media {
namespace {
namespace fs = std::filesystem;
namespace files = companion_files;

fs::path referencedFile(const fs::path &ini, Kind kind) {
    const auto value = maintenance::readIniValue(ini.wstring(), L"Plugin.Kiki", setting(kind));
    if (value.empty()) return {};
    const fs::path path(value);
    return (path.is_absolute() ? path : ini.parent_path() / path).lexically_normal();
}

std::vector<fs::path> ownedFiles(const fs::path &ini, Kind kind) {
    std::vector<fs::path> found;
    const auto prefix = ini.stem().wstring() + suffix(kind);
    std::error_code error;
    for (fs::directory_iterator entry(ini.parent_path(), error), end;
         !error && entry != end; entry.increment(error)) {
        const auto path = entry->path();
        const auto name = path.filename().wstring();
        // A single extension also excludes interrupted staging and backup files.
        if (files::regularFile(path) && name.size() > prefix.size() &&
            _wcsnicmp(name.c_str(), prefix.c_str(), prefix.size()) == 0 &&
            name.find(L'.', prefix.size()) == std::wstring::npos)
            found.push_back(path);
    }
    std::sort(found.begin(), found.end());
    return found;
}

bool usedByAnotherIni(const fs::path &media, const fs::path &ini, Kind kind) {
    std::error_code error;
    for (fs::directory_iterator entry(ini.parent_path(), error), end;
         !error && entry != end; entry.increment(error)) {
        const auto &path = entry->path();
        if (_wcsicmp(path.extension().c_str(), L".ini") != 0 || files::samePath(path, ini)) continue;
        // Keep the file if another settings file cannot be checked safely.
        std::ifstream readable(path, std::ios::binary);
        if (!readable || files::samePath(referencedFile(path, kind), media)) return true;
    }
    return !!error; // An incomplete inventory cannot authorize deleting a shared file.
}

bool managedHere(const fs::path &media, const fs::path &ini, Kind kind) {
    if (!files::samePath(media.parent_path(), ini.parent_path())) return false;
    std::wstring name = media.filename().wstring();
    for (auto &ch : name) ch = static_cast<wchar_t>(std::towlower(ch));
    // Only the naming convention Gadget creates belongs to its cleanup scope.
    const auto at = name.rfind(suffix(kind));
    return at != std::wstring::npos && at > 0 &&
        name.find(L'.', at + std::wcslen(suffix(kind))) == std::wstring::npos;
}

void setError(std::wstring *error, const std::wstring &message) {
    if (error) *error = message;
}
}  // namespace

const wchar_t *setting(Kind kind) { return kind == Kind::Video ? L"TopperVideo" : L"TopperImage"; }
const wchar_t *suffix(Kind kind) { return kind == Kind::Video ? L".topper." : L".topper-image."; }

Source source(const std::wstring &table, Kind kind) {
    if (table.empty()) return {};
    media_installation::migrateLegacySources(table);
    return media_installation::catalog().read(existing(table, kind));
}

bool recordSource(const std::wstring &table, Kind kind, const Source &value, std::wstring *error) {
    const auto media = existing(table, kind);
    return media_installation::migrateLegacySources(table, error) &&
        (media.empty() || media_installation::catalog().record(media, value, error));
}

Inventory inventory(const std::wstring &table) {
    return {{existing(table, Kind::Video), source(table, Kind::Video)},
            {existing(table, Kind::Image), source(table, Kind::Image)}};
}

Action actionFor(const Inventory &installed, Kind kind, const std::wstring &row) {
    return media_installation::actionFor(installed.get(kind), row, installed.any());
}

const wchar_t *actionLabel(Action action) {
    return media_installation::actionLabel(action, true);
}

std::wstring removalQuestion(const std::wstring &table, const std::wstring &label) {
    return L"Remove " + label + L"?\r\n\r\n" + scopeDescription(table) +
        L"\r\n\r\nThe topper reference will be cleared. Files still used by another INI "
        L"in this folder, and files outside Gadget's naming convention, are kept.";
}

std::wstring iniPath(const std::wstring &table, bool folderNamed) {
    return files::destination(table, files::Kind::Ini,
        folderNamed ? files::Mode::Shared : files::Mode::PerTable).wstring();
}

std::wstring destination(const std::wstring &table, Kind kind,
                         const std::wstring &extension, bool folderNamed) {
    if (table.empty()) return {};
    const fs::path file(iniPath(table, folderNamed));
    return (file.parent_path() / (file.stem().wstring() + suffix(kind) + extension)).wstring();
}

std::wstring existing(const std::wstring &table, Kind kind) {
    if (table.empty()) return {};
    const auto media = referencedFile(iniPath(table), kind);
    return files::regularFile(media) ? media.wstring() : std::wstring();
}

std::wstring replacementPath(const std::wstring &table, Kind kind,
                             const std::wstring &extension, bool folderNamed) {
    const auto target = destination(table, kind, extension, folderNamed);
    return files::regularFile(target) ? target : existing(table, kind);
}

std::wstring scopeDescription(const std::wstring &table, bool folderNamed) {
    const auto ini = iniPath(table, folderNamed);
    const bool shared = files::samePath(ini, files::namedPath(table, files::Kind::Ini, files::Mode::Shared));
    return shared ? L"This topper is shared by table versions using the folder's INI."
                  : L"This table uses its own INI for the topper.";
}

bool install(const std::wstring &source, const std::wstring &table, Kind kind,
             const std::wstring &extension, bool folderNamed,
             std::wstring *installedPath, std::wstring *error, const Source &origin) {
    if (!media_installation::migrateLegacySources(table, error)) return false;
    const auto target = destination(table, kind, extension, folderNamed);
    const auto ini = iniPath(table, folderNamed);
    const auto staged = target + L".kiki-install.tmp";
    DeleteFileW(staged.c_str());
    if (!CopyFileW(source.c_str(), staged.c_str(), TRUE)) {
        setError(error, L"Cannot copy the topper media: " + windowsError(GetLastError()));
        return false;
    }
    if (!MoveFileExW(staged.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        const auto failure = GetLastError();
        DeleteFileW(staged.c_str());
        setError(error, L"Cannot place the topper media: " + windowsError(failure));
        return false;
    }
    if (!maintenance::setIniValue(ini, L"Plugin.Kiki", setting(kind), fs::path(target).filename().wstring(), error))
        return false;
    // A manual replacement clears stale catalog identity as part of installation.
    if (!recordSource(table, kind, origin, error)) return false;
    // Retire other extensions of this INI's media, preserving any file still
    // explicitly referenced by a different table's settings.
    for (const auto &old : ownedFiles(ini, kind))
        if (!files::samePath(old, target) && !usedByAnotherIni(old, ini, kind))
            if (DeleteFileW(old.c_str())) media_installation::catalog().forget(old.wstring());
    if (installedPath) *installedPath = target;
    if (error) error->clear();
    return true;
}

bool remove(const std::wstring &table, Kind kind, std::wstring *error) {
    if (!media_installation::migrateLegacySources(table, error)) return false;
    const auto media = existing(table, kind);
    if (media.empty()) {
        setError(error, L"No topper media is configured for this table.");
        return false;
    }
    const auto ini = iniPath(table);
    const bool keepFile = !managedHere(media, ini, kind) || usedByAnotherIni(media, ini, kind);
    if (!keepFile && !DeleteFileW(media.c_str())) {
        setError(error, L"Cannot remove the topper media: " + windowsError(GetLastError()));
        return false;
    }
    if (!maintenance::setIniValue(ini, L"Plugin.Kiki", setting(kind), L"", error)) return false;
    if (!keepFile && !media_installation::catalog().forget(media, error)) return false;
    if (error) error->clear();
    return true;
}

}  // namespace kiki::native::backglass::topper_media
