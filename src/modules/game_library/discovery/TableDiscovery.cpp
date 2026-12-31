#include "../../runtime/packages/SystemDefinitions.h"
#include "GameDiscovery.h"
#include "modules/game_import/archive/rom_set/RomSet.h"
#include "modules/vpx/companion_files/CompanionFiles.h"

#include "GameDiscoveryFilesystem.h"
#include "modules/game_library/onboarding/LibraryOnboarding.h"
#include "modules/game_library/stern/SternReleaseCatalog.h"
#include "modules/game_library/GameNames.h"
#include "../inspection/RootInspection.h"

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <set>

namespace fs = std::filesystem;

namespace kiki::native {
namespace detail = game_discovery_detail;
namespace {

std::wstring extractedRootDisplayName(const inspect::RootReport &root) {
    std::wstring game = wide(root.identity.gameId);
    const std::wstring catalogName =
        game_names::canonical(game);
    if (!catalogName.empty()) return catalogName;
    std::replace(game.begin(), game.end(), L'_', L' ');
    bool capitalize = true;
    for (wchar_t &character : game) {
        if (capitalize) character = std::towupper(character);
        capitalize = character == L' ' || character == L'-';
    }
    const std::wstring version = wide(root.identity.version);
    return game + (version.empty() ? L"" : L"  " + version);
}

struct ProfileSidecar {
    std::wstring path;
    std::wstring profile;
};

bool selectUnambiguousProfile(const std::vector<ProfileSidecar> &sidecars,
                              TableEntry *entry) {
    if (sidecars.empty()) return false;
    const std::wstring &profile = sidecars.front().profile;
    if (std::any_of(sidecars.begin() + 1, sidecars.end(),
                    [&](const ProfileSidecar &sidecar) {
                        return _wcsicmp(sidecar.profile.c_str(),
                                        profile.c_str()) != 0;
                    }))
        return false;
    entry->profileId = profile;
    if (sidecars.size() == 1)
        entry->tableIni = sidecars.front().path;
    return true;
}

void populateProfile(TableEntry *entry) {
    std::set<std::wstring> effectiveInis;
    for (const std::wstring &table : entry->tableFiles) {
        const auto ini = companion_files::existing(table, companion_files::Kind::Ini);
        if (!ini.empty()) effectiveInis.insert(detail::lower(ini.wstring()));
    }
    std::vector<ProfileSidecar> allProfiles;
    std::vector<ProfileSidecar> matchingProfiles;
    for (const std::wstring &sidecar : detail::iniFiles(entry->directory)) {
        const std::wstring profile = detail::iniValue(sidecar, L"ProfileId");
        if (profile.empty()) continue;
        ProfileSidecar candidate{sidecar, profile};
        allProfiles.push_back(candidate);
        if (effectiveInis.count(detail::lower(sidecar))) matchingProfiles.push_back(std::move(candidate));
    }
    if (selectUnambiguousProfile(matchingProfiles, entry)) return;

    const std::wstring projectFile =
        joinPath(entry->directory, L"kiki-project.ini");
    if (regularFile(projectFile)) {
        entry->profileId = detail::projectValue(projectFile, L"profile");
        if (!entry->profileId.empty()) return;
    }
    // A sidecar outside the effective table/folder lookup cannot configure a table. Only ROM-only workspaces may fall back to an unambiguous INI.
    if (entry->tableFiles.empty())
        selectUnambiguousProfile(allProfiles, entry);
}

bool containsGameExecutable(const std::wstring &root) {
    // Candidate discovery is cheap; selected-root inspection validates the
    // native manifest and files before setup or launch.
    if (regularFile(joinPath(root, L"native-game.json"))) return true;
    const auto catalog = kiki::native::systems::definitions()->catalog;
    if (catalog && regularFile(joinPath(root, catalog->label("localFile")))) return true;
    const std::wstring games = joinPath(root, L"games");
    for (const std::wstring &gameDirectory : detail::childDirectories(games)) {
        if (regularFile(joinPath(gameDirectory, L"game"))) return true;
    }
    return false;
}

// The shape of a PinMAME Spike 2 set file name, <stem>_<digits>[h|e].zip
// (dpool_116h.zip). Only a cheap filter: inspection reads the set itself.
bool romSetFileName(std::wstring name) {
    std::transform(name.begin(), name.end(), name.begin(),
                   [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    if (name.size() < 9 || name.compare(name.size() - 4, 4, L".zip") != 0) return false;
    std::wstring stem = name.substr(0, name.size() - 4);
    rom_set::SetName edition;
    if (rom_set::recognizeSetPath(name, &edition)) return true;
    // Canonical <profile>-M.mm.p.zip also covers developer releases.
    const auto dash = stem.rfind(L'-');
    if (dash != std::wstring::npos) {
        if (!dash || stem.find_first_not_of(L"abcdefghijklmnopqrstuvwxyz0123456789_") != dash)
            return false;
        const auto version = stem.substr(dash + 1);
        return !version.empty() && version.front() != L'.' && version.back() != L'.' &&
               version.find(L"..") == std::wstring::npos &&
               version.find_first_not_of(L"0123456789.") == std::wstring::npos &&
               std::count(version.begin(), version.end(), L'.') == 2;
    }
    if (stem.back() == L'h' || stem.back() == L'e') stem.pop_back();
    const std::size_t underscore = stem.rfind(L'_');
    if (underscore == std::wstring::npos || underscore == 0) return false;
    const std::wstring digits = stem.substr(underscore + 1);
    return (digits.size() == 3 || digits.size() == 4) &&
           std::all_of(digits.begin(), digits.end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; }) &&
           std::all_of(stem.begin(), stem.begin() + static_cast<std::ptrdiff_t>(underscore),
                       [](wchar_t c) { return (c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9'); });
}

void populateExtractedRomRoots(TableEntry *entry) {
    const std::wstring images =
        library_onboarding::plannedStorageDirectory(entry->directory, L"images", {});
    // Extracted games and ZIP sets share the same images folder.
    std::error_code failure;
    for (fs::directory_iterator item(images, failure), end; !failure && item != end;
         item.increment(failure)) {
        std::error_code kind;
        if ((item->is_directory(kind) && containsGameExecutable(item->path().wstring())) ||
            (item->is_regular_file(kind) &&
             (romSetFileName(item->path().filename().wstring()) ||
              (_wcsicmp(item->path().extension().c_str(), L".zip") == 0 &&
               regularFile(item->path().wstring() + rom_set::vpmuSuffix)))))
            entry->extractedRomRoots.push_back(item->path().wstring());
    }
    std::sort(entry->extractedRomRoots.begin(),
              entry->extractedRomRoots.end(),
              [](const auto &left, const auto &right) {
                  return _wcsicmp(left.c_str(), right.c_str()) < 0;
              });
}

void populateWorkspaceMetadata(TableEntry *entry) {
    populateProfile(entry);
    populateExtractedRomRoots(entry);
}

void sortByTitle(std::vector<TableEntry> *entries) {
    std::sort(entries->begin(), entries->end(),
              [](const TableEntry &left, const TableEntry &right) {
                  return _wcsicmp(left.title.c_str(), right.title.c_str()) < 0;
              });
}

}  // namespace

std::vector<std::wstring> installedRomRoots(const std::wstring &directory) {
    TableEntry entry;
    entry.directory = directory;
    populateExtractedRomRoots(&entry);
    return std::move(entry.extractedRomRoots);
}

TableEntry standaloneExtractedRootEntry(
    const inspect::RootReport &root,
    const std::wstring &registeredDirectory) {
    TableEntry entry;
    entry.directory = registeredDirectory;
    if (root.layoutStatus != "complete" || root.identity.gameId.empty() ||
        root.identity.version.empty() || root.runtime.gameBinary.empty())
        return entry;
    entry.title = extractedRootDisplayName(root);
    entry.extractedRomRoots.push_back(root.path);
    entry.profileId = wide(root.identity.gameId);
    std::transform(entry.profileId.begin(), entry.profileId.end(),
                   entry.profileId.begin(), [](wchar_t character) {
                       return std::towupper(character);
                   });
    entry.profileId += L"/" + wide(root.identity.version);
    entry.standaloneExtractedRoot = true;
    return entry;
}

std::vector<TableEntry> discoverRegisteredTables(
    const std::vector<std::wstring> &tableDirectories, SessionLog *log) {
    std::vector<TableEntry> result;
    std::set<std::wstring> seen;
    for (const std::wstring &directory : tableDirectories) {
        if (directory.empty() || !seen.insert(detail::lower(directory)).second)
            continue;
        TableEntry entry;
        entry.directory = directory;
        entry.title = fs::path(directory).filename().wstring();
        if (!directoryExists(directory)) {
            if (log)
                log->write(L"[tables] registered folder is unavailable: " +
                           directory);
            result.push_back(std::move(entry));
            continue;
        }
        entry.tableFiles = detail::tableFiles(directory);
        populateWorkspaceMetadata(&entry);
        const std::wstring projectFile = joinPath(directory, L"kiki-project.ini");
        const std::wstring kikiDirectory =
            library_onboarding::tableKikiDirectory(directory);
        if (entry.tableFiles.empty() && entry.profileId.empty() &&
            !directoryExists(kikiDirectory) && !regularFile(projectFile)) {
            TableEntry extracted = standaloneExtractedRootEntry(
                inspect::inspectRoot(directory), directory);
            if (extracted.standaloneExtractedRoot) {
                if (log)
                    log->write(L"[tables] loaded standalone extracted root " +
                               extracted.title + L" at " + directory);
                result.push_back(std::move(extracted));
                continue;
            }
        }
        if (log)
            log->write(L"[tables] loaded registered game " + entry.title +
                       L" at " + directory);
        result.push_back(std::move(entry));
    }
    sortByTitle(&result);
    return result;
}

TableFolderScan scanTableFolders(const std::wstring &parent,
                                const std::atomic<bool> &cancel) {
    TableFolderScan result;
    std::vector<std::wstring> directories;
    std::error_code error;
    const auto inspectFolder = [&](const fs::path &folder) {
        bool workspace = false;
        for (fs::directory_iterator at(folder, error), end; !error && at != end;
             at.increment(error)) {
            if (cancel) return;
            const auto attributes = GetFileAttributesW(at->path().c_str());
            if (attributes == INVALID_FILE_ATTRIBUTES) {
                error = std::error_code(GetLastError(), std::system_category());
                return;
            }
            const bool directory = (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            const auto name = detail::lower(at->path().filename().wstring());
            if ((!directory && detail::lower(at->path().extension().wstring()) == L".vpx") ||
                (directory && name == L"kiki") || (!directory && name == L"kiki-project.ini"))
                workspace = true;
            if (!directory && detail::lower(at->path().extension().wstring()) == L".ini" &&
                !detail::iniValue(at->path().wstring(), L"ProfileId").empty()) workspace = true;
        }
        if (workspace && !error && !cancel) directories.push_back(folder.wstring());
    };
    inspectFolder(fs::path(parent));
    if (error) {
        result.error = L"Could not scan the selected folder: " + wide(error.message());
        return result;
    }
    for (fs::directory_iterator at(parent, error), end; !error && at != end;
         at.increment(error)) {
        if (cancel) return {};
        const auto attributes = GetFileAttributesW(at->path().c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES) {
            error = std::error_code(GetLastError(), std::system_category());
            break;
        }
        if (!(attributes & FILE_ATTRIBUTE_DIRECTORY) ||
            (attributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
            detail::lower(at->path().filename().wstring()) == L"kiki") continue;
        inspectFolder(at->path());
        if (error) break;
    }
    if (error) {
        result.error = L"Could not scan the table folders: " + wide(error.message());
        return result;
    }
    for (const auto &directory : directories) {
        if (cancel) return {};
        auto tables = discoverRegisteredTables({directory});
        if (!tables.empty()) result.tables.push_back(std::move(tables.front()));
    }
    sortByTitle(&result.tables);
    return result;
}

}  // namespace kiki::native
