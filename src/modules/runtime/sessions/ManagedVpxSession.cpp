#define WIN32_LEAN_AND_MEAN
#include <kiki/kiki_save_paths.h>
#include "ManagedVpxSession.h"
#include "modules/updates/installation/IniFileDetail.h"
#include "modules/vpx/table_script/TableScript.h"
#include "modules/vpx/companion_files/CompanionFiles.h"
#include "modules/game_library/stern/SternGameCode.h"
#include "modules/game_import/archive/rom_set/RomSet.h"
#include "modules/game_library/inspection/RootInspectionDetail.h"
#include <kiki/kiki_rom_profiles.h>

#include <winsock2.h>
#include <ws2tcpip.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <cwctype>
#include <vector>

namespace fs = std::filesystem;

namespace kiki::native::managed_vpx {
namespace {

constexpr wchar_t kJournalName[] = L"managed-vpx-session.ini";

fs::path tableImage(const fs::path &table, const fs::path &canonical, const std::wstring &profile,
                    const std::wstring &installationGame, const std::wstring &version,
                    const std::vector<rom_launch::RuntimeProfileCatalogEntry> &profiles) {
    auto archive = canonical;
    archive += L".zip";
    std::error_code ec;
    if (fs::exists(archive, ec) || ec) return archive;
    // The runtime knows directory aliases even for releases absent from
    // Stern's download page. Only use the offline catalog without a match.
    std::wstring game;
    for (const auto &machine : profiles) {
        if (_wcsicmp(machine.profileId.c_str(), profile.c_str()) != 0) continue;
        if (!game.empty() || machine.gameVersion != version || machine.gameDirectory.empty() ||
            machine.gameDirectory.find_first_not_of(L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") !=
                std::wstring::npos) return canonical;
        game = machine.gameDirectory;
    }
    if (game.empty()) {
        if (const auto *image = stern::findSdImage(profile))
            game = stern::imageGameDirectory(*image);
        else game = installationGame;
    }
    // Match the plugin: only a missing canonical image permits the catalog's
    // internal game-directory alias. Never hide damage or an access failure.
    std::error_code error;
    const auto status = fs::symlink_status(canonical, error);
    if ((error && error != std::errc::no_such_file_or_directory) ||
        status.type() != fs::file_type::not_found) return canonical;
    if (game != installationGame) {
        const auto candidate = canonical.parent_path() / (game + L"-" + version);
        const auto alias = fs::symlink_status(candidate, error);
        if (error && error != std::errc::no_such_file_or_directory) return canonical;
        if (alias.type() != fs::file_type::not_found) {
            fs::directory_iterator entry(candidate / L"games", error), end;
            bool found = false;
            for (; !error && entry != end; entry.increment(error)) {
                if (!entry->is_directory(error)) continue;
                if (!fs::is_regular_file(entry->path() / L"game", error)) {
                    if (error == std::errc::no_such_file_or_directory) error.clear();
                    continue;
                }
                if (found || entry->path().filename() != game) return canonical;
                found = true;
            }
            return !error && found ? candidate : canonical;
        }
    }
    // Only look through renamed archives when both extracted paths are absent.
    if (kiki::spike2::machineFor(utf8(game))) {
        const auto match = kiki::spike2::findRomSet(canonical.parent_path(), {}, utf8(profile),
            [](const fs::path &file) -> std::string {
                const auto root = inspect::detail::inspectRomSetRoot(file.wstring(), inspect::InspectionDepth::Identity);
                if (root.runtime.platform != "spike2" || root.identity.gameId.empty()) return {};
                const auto id = rom_set::spike2ProfileGame(root.identity.titleDirectory, root.identity.gameId);
                return id + "/" + root.identity.version;
            }, table);
        if (!match.empty()) return match;
    }
    return canonical;
}

void setError(std::wstring *error, const std::wstring &message) {
    if (error) *error = message;
}

bool readBytes(const std::wstring &path, std::vector<char> *bytes) {
    std::ifstream input(fs::path(path), std::ios::binary);
    if (!input) return false;
    bytes->assign(std::istreambuf_iterator<char>(input), {});
    return input.good() || input.eof();
}

bool sameBytes(const std::wstring &left, const std::wstring &right) {
    std::vector<char> leftBytes, rightBytes;
    return readBytes(left, &leftBytes) && readBytes(right, &rightBytes) &&
           leftBytes == rightBytes;
}

bool copyExactly(const std::wstring &source, const std::wstring &destination,
                 std::wstring *error) {
    if (!CopyFileW(source.c_str(), destination.c_str(), FALSE)) {
        setError(error, L"Could not preserve " + source + L": " +
                            windowsError(GetLastError()));
        return false;
    }
    return true;
}

std::wstring journalValue(const std::wstring &journal, const wchar_t *key) {
    std::vector<wchar_t> value(32768);
    const DWORD count = GetPrivateProfileStringW(
        L"ManagedVpxSession", key, L"", value.data(),
        static_cast<DWORD>(value.size()), journal.c_str());
    return std::wstring(value.data(), count);
}

bool writeJournal(const SidecarLease &lease, std::wstring *error) {
    const std::pair<const wchar_t *, const std::wstring *> fields[] = {
        {L"TableIni", &lease.tableIni},
        {L"RecoveryDirectory", &lease.recoveryDirectory},
        {L"OriginalCopy", &lease.originalCopy},
        {L"ManagedCopy", &lease.managedCopy},
    };
    for (const auto &[key, value] : fields) {
        if (!WritePrivateProfileStringW(L"ManagedVpxSession", key,
                                        value->c_str(), lease.journal.c_str())) {
            setError(error, L"Could not write the managed VPX recovery journal: " +
                                windowsError(GetLastError()));
            return false;
        }
    }
    const std::wstring port = std::to_wstring(lease.port);
    if (!WritePrivateProfileStringW(L"ManagedVpxSession", L"Port",
                                    port.c_str(), lease.journal.c_str())) {
        setError(error, L"Could not finalize the managed VPX recovery journal.");
        return false;
    }
    WritePrivateProfileStringW(nullptr, nullptr, nullptr, lease.journal.c_str());
    return true;
}

bool applyManagedSettings(const std::wstring &tableIni, std::uint16_t port,
                          const TopperHandoff &topper, bool nativeWithoutToolkit,
                          int showStartupMessages, std::wstring *error) {
    std::vector<std::pair<std::wstring, std::wstring>> textValues;
    if (port) textValues = {{L"Enable", L"1"}, {L"Control", L"1"},
                           {L"ControlBindAddress", L"127.0.0.1"}};
    if (nativeWithoutToolkit) textValues = {{L"Enable", L"1"},
        {L"Control", L"0"}, {L"ControlPort", L"0"}};
    if (showStartupMessages >= 0)
        textValues.emplace_back(L"ShowStartupMessages", showStartupMessages ? L"1" : L"0");
    if (!topper.layoutPath.empty())
        textValues.emplace_back(L"TopperLayout", topper.layoutPath);
    else if (topper.suppressLayout)
        textValues.emplace_back(L"TopperLayout", L"");
    if (topper.suppressVideo)
        textValues.emplace_back(L"TopperVideo", L"");
    if (topper.suppressImage)
        textValues.emplace_back(L"TopperImage", L"");
    for (const auto &[key, value] : textValues) {
        if (!WritePrivateProfileStringW(L"Plugin.Kiki", key.c_str(),
                                        value.c_str(), tableIni.c_str())) {
            setError(error, L"Could not prepare the table's managed Kiki settings: " +
                                windowsError(GetLastError()));
            return false;
        }
    }
    const std::wstring portText = std::to_wstring(port);
    if (port && !WritePrivateProfileStringW(L"Plugin.Kiki", L"ControlPort",
                                    portText.c_str(), tableIni.c_str())) {
        setError(error, L"Could not assign the managed Kiki control port.");
        return false;
    }
    WritePrivateProfileStringW(nullptr, nullptr, nullptr, tableIni.c_str());
    return true;
}

std::wstring uniqueRecoveryDirectory(const PortablePaths &paths) {
    SYSTEMTIME time{};
    GetLocalTime(&time);
    wchar_t name[96]{};
    swprintf(name, std::size(name),
             L"managed-vpx-%04u%02u%02u-%02u%02u%02u-%lu",
             time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute,
             time.wSecond, GetCurrentProcessId());
    return joinPath(paths.backupDirectory, name);
}

}  // namespace

std::wstring existingTableSidecar(const std::wstring &tableFile) {
    return companion_files::existing(tableFile, companion_files::Kind::Ini).wstring();
}

std::wstring resolvedTableProfileId(
    const std::wstring &tableFile,
    const std::wstring &fallbackProfileId) {
    const auto scriptProfile = table_script::profileFromLocalOverride(tableFile);
    if (!scriptProfile.empty()) return wide(scriptProfile);
    const std::wstring sidecar = existingTableSidecar(tableFile);
    std::vector<wchar_t> configured(32768);
    if (!sidecar.empty()) {
        GetPrivateProfileStringW(
            L"Plugin.Kiki", L"ProfileId", L"", configured.data(),
            static_cast<DWORD>(configured.size()), sidecar.c_str());
    }
    const std::wstring candidate = configured.front()
        ? std::wstring(configured.data()) : fallbackProfileId;
    const size_t slash = candidate.find(L'/');
    return slash != std::wstring::npos && slash != 0 &&
            slash + 1 < candidate.size()
        ? candidate : std::wstring();
}

namespace {

enum class TableStorage { Images, States };

std::wstring resolvedTableStoragePath(const std::wstring &tableFile,
                                      const std::wstring &fallbackProfileId,
                                      TableStorage storage,
                                      const std::vector<rom_launch::RuntimeProfileCatalogEntry> &profiles = {},
                                      bool selectedRom = false) {
    if (tableFile.empty()) return {};
    const std::wstring profileId = selectedRom ? fallbackProfileId : resolvedTableProfileId(
        tableFile, fallbackProfileId);
    const size_t slash = profileId.find(L'/');
    if (slash == std::wstring::npos || slash == 0 ||
        slash + 1 >= profileId.size())
        return {};

    const fs::path tableDirectory = fs::path(tableFile).parent_path();
    if (tableDirectory.empty()) return {};
    const fs::path kikiDirectory = tableDirectory / L"kiki";
    const bool images = storage == TableStorage::Images;
    const std::wstring sidecar = existingTableSidecar(tableFile);
    std::vector<wchar_t> configured(32768);
    if (!sidecar.empty()) {
        GetPrivateProfileStringW(
            L"Plugin.Kiki", images ? L"ImagesPath" : L"StatesPath", L"",
            configured.data(), static_cast<DWORD>(configured.size()),
            sidecar.c_str());
    }

    // Gadget writes UTF-8 sidecars. The Windows profile API also supports older
    // ANSI and UTF-16 INIs, but decodes UTF-8 paths using the system code page.
    std::wstring configuredRoot(configured.data());
    std::string bytes;
    if (!sidecar.empty() && maintenance::detail::readSmallFile(sidecar, &bytes, nullptr)) {
        const auto value = maintenance::detail::locate(bytes, "Plugin.Kiki", images ? "ImagesPath" : "StatesPath").rawValue;
        const auto decoded = wide(value);
        if (!decoded.empty() && value.find_first_of("\"'") != 0) configuredRoot = decoded;
    }
    fs::path storageRoot;
    if (!configuredRoot.empty()) {
        storageRoot = fs::path(configuredRoot);
        if (storageRoot.is_relative()) storageRoot = tableDirectory / storageRoot;
    } else {
        std::error_code error;
        if (fs::is_directory(kikiDirectory / L"root", error) && !error)
            return (kikiDirectory / (images ? L"root" : L"state"))
                .lexically_normal().wstring();
        storageRoot = kikiDirectory / (images ? L"images" : L"states");
    }

    if (!images) storageRoot = kiki::saves::tableRoot(tableDirectory, configuredRoot);
    if (images && _wcsicmp(storageRoot.extension().c_str(), L".zip") == 0)
        return storageRoot.lexically_normal().wstring();
    std::wstring installation = profileId.substr(0, slash);
    std::transform(installation.begin(), installation.end(),
                   installation.begin(), [](wchar_t character) {
                       return static_cast<wchar_t>(std::towlower(character));
                   });
    const auto version = profileId.substr(slash + 1);
    const auto canonical = (storageRoot / (installation + L"-" + version)).lexically_normal();
    // ROM aliases must never redirect the matching save directory.
    return images ? tableImage(tableDirectory, canonical, profileId, installation, version, profiles).wstring() : canonical.wstring();
}

}  // namespace

std::wstring resolvedTableStatePath(const std::wstring &tableFile,
                                    const std::wstring &fallbackProfileId, bool selectedRom) {
    return resolvedTableStoragePath(tableFile, fallbackProfileId, TableStorage::States, {}, selectedRom);
}

std::wstring resolvedTableImagePath(const std::wstring &tableFile,
                                    const std::wstring &fallbackProfileId,
                                    const std::vector<rom_launch::RuntimeProfileCatalogEntry> &profiles) {
    return resolvedTableStoragePath(tableFile, fallbackProfileId, TableStorage::Images, profiles);
}

std::vector<std::wstring> existingTableStatePaths(
    const std::wstring &tableFile, const std::wstring &fallbackProfileId,
    std::wstring *error) {
    if (error) error->clear();
    std::vector<std::wstring> result;
    const fs::path selected = resolvedTableStatePath(tableFile, fallbackProfileId);
    if (selected.empty()) return result;
    std::error_code ec;
    if (fs::is_directory(selected, ec) && !ec) result.push_back(selected.wstring());
    const auto root = selected.parent_path();
    ec.clear();
    if (!fs::exists(root, ec) && !ec) return result;
    fs::directory_iterator entry(root, ec), end;
    for (; !ec && entry != end; entry.increment(ec)) {
        const auto path = entry->path();
        if (path == selected) continue;
        // A sibling must be an initialized runtime save, not an arbitrary
        // folder found next to it. No recursive traversal of table contents.
        std::error_code markerError;
        if (fs::is_regular_file(path / L".kiki-state-v1", markerError) && !markerError)
            result.push_back(path.wstring());
    }
    if (ec) setError(error, L"Existing game saves could not be listed: " + root.wstring());
    return result;
}

std::uint16_t chooseAvailableLoopbackPort(std::wstring *error) {
    WSADATA data{};
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) {
        setError(error, L"Windows sockets could not choose a managed VPX port.");
        return 0;
    }
    SOCKET socket = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (socket == INVALID_SOCKET) {
        WSACleanup();
        setError(error, L"Could not create a loopback socket.");
        return 0;
    }
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0;
    std::uint16_t port = 0;
    if (bind(socket, reinterpret_cast<sockaddr *>(&address), sizeof(address)) == 0) {
        int length = sizeof(address);
        if (getsockname(socket, reinterpret_cast<sockaddr *>(&address),
                        &length) == 0)
            port = ntohs(address.sin_port);
    }
    closesocket(socket);
    WSACleanup();
    if (!port) setError(error, L"Windows could not reserve a loopback port.");
    else if (error) error->clear();
    return port;
}

bool prepareSidecarLease(const PortablePaths &paths,
                         const std::wstring &tableIni, std::uint16_t port,
                         SidecarLease *lease, std::wstring *error,
                         const TopperHandoff &topper, bool nativeWithoutToolkit,
                         int showStartupMessages) {
    if (showStartupMessages < -1 || showStartupMessages > 1 ||
        (showStartupMessages >= 0 && (!port || nativeWithoutToolkit))) {
        setError(error, L"Startup messages apply only to an emulated Kiki session.");
        return false;
    }
    if (nativeWithoutToolkit && port) {
        setError(error, L"Native table sessions do not support toolkit attachment.");
        return false;
    }
    if (!lease || !regularFile(tableIni)) {
        setError(error, L"Choose an existing table INI.");
        return false;
    }
    // Only emulated sessions supply a startup-message preference. Native
    // sessions can also have a toolkit port, but never select a SPIKE CPU.
    if (showStartupMessages >= 0) {
        wchar_t backend[64]{};
        GetPrivateProfileStringW(L"Plugin.Kiki", L"CpuBackend", L"", backend, 64, tableIni.c_str());
        if (!_wcsicmp(backend, L"unicorn") || !_wcsicmp(backend, L"portable-c")) {
            setError(error, L"This table selects a retired CPU. Clear CpuBackend under [Plugin.Kiki] "
                            L"to use the automatic setting. The file is unchanged.\r\n\r\n" + tableIni);
            return false;
        }
    }
    SidecarLease prepared;
    prepared.tableIni = tableIni;
    prepared.port = port;
    prepared.recoveryDirectory = uniqueRecoveryDirectory(paths);
    prepared.originalCopy = joinPath(prepared.recoveryDirectory, L"original.ini");
    prepared.managedCopy = joinPath(prepared.recoveryDirectory, L"managed.ini");
    prepared.journal = joinPath(paths.configDirectory, kJournalName);
    std::error_code ec;
    fs::create_directories(fs::path(prepared.recoveryDirectory), ec);
    if (ec || !copyExactly(tableIni, prepared.originalCopy, error)) return false;
    if (!applyManagedSettings(tableIni, port, topper, nativeWithoutToolkit, showStartupMessages, error)) {
        CopyFileW(prepared.originalCopy.c_str(), tableIni.c_str(), FALSE);
        return false;
    }
    if (!copyExactly(tableIni, prepared.managedCopy, error) ||
        !writeJournal(prepared, error)) {
        CopyFileW(prepared.originalCopy.c_str(), tableIni.c_str(), FALSE);
        return false;
    }
    *lease = std::move(prepared);
    if (error) error->clear();
    return true;
}

bool restoreSidecarLease(const SidecarLease &lease, std::wstring *error) {
    if (!regularFile(lease.originalCopy) || !regularFile(lease.managedCopy) ||
        !regularFile(lease.tableIni)) {
        setError(error, L"The managed VPX recovery files are incomplete.");
        return false;
    }
    const std::wstring temporary = lease.tableIni + L".kiki-restore.tmp";
    if (sameBytes(lease.tableIni, lease.managedCopy)) {
        if (!copyExactly(lease.originalCopy, temporary, error)) return false;
    } else {
        namespace ini = maintenance::detail;
        std::string original, managed, current;
        if (!ini::readSmallFile(lease.originalCopy, &original, error) ||
            !ini::readSmallFile(lease.managedCopy, &managed, error) ||
            !ini::readSmallFile(lease.tableIni, &current, error)) return false;
        // VPX rewrites its INI at exit (including dropping empty settings).
        // Keep CpuBackend recovery for sessions interrupted before the selector was retired.
        // Undo only our values, retaining every unrelated byte and any later
        // explicit replacement of a setting we temporarily owned.
        for (const auto *key : {"Enable", "Control", "ControlBindAddress",
                "ControlPort", "CpuBackend", "ShowStartupMessages", "TopperLayout", "TopperVideo", "TopperImage"}) {
            const auto before = ini::locate(original, "Plugin.Kiki", key);
            const auto during = ini::locate(managed, "Plugin.Kiki", key);
            const auto now = ini::locate(current, "Plugin.Kiki", key);
            const auto absent = std::string::npos;
            if (before.rawValue == during.rawValue &&
                (before.keyStart == absent) == (during.keyStart == absent)) continue;
            if (now.rawValue != during.rawValue) continue;
            if (before.keyLines.size() > 1 || during.keyLines.size() > 1 ||
                now.keyLines.size() > 1) {
                setError(error, L"Duplicate managed INI settings require manual recovery: " + lease.originalCopy);
                return false;
            }
            std::string restored = before.keyStart == absent ? std::string()
                : original.substr(before.keyStart, before.keyEnd - before.keyStart);
            const auto insertionEnd = now.keyStart == absent ? now.sectionEnd : now.keyEnd;
            if (!restored.empty() && restored.back() != '\n' && insertionEnd < current.size())
                restored += ini::newlineOf(current);
            if (!restored.empty() || now.keyStart != absent)
                ini::spliceSetting(&current, now, "Plugin.Kiki", restored,
                                   ini::newlineOf(current));
        }
        std::ofstream output(fs::path(temporary), std::ios::binary | std::ios::trunc);
        output.write(current.data(), current.size());
        output.close();
        if (!output) {
            setError(error, L"Could not write the restored table INI.");
            return false;
        }
    }
    if (!MoveFileExW(temporary.c_str(), lease.tableIni.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(temporary.c_str());
        setError(error, L"Could not restore the table INI: " +
                            windowsError(GetLastError()));
        return false;
    }
    if (!lease.journal.empty()) DeleteFileW(lease.journal.c_str());
    if (!lease.originalCopy.empty()) DeleteFileW(lease.originalCopy.c_str());
    if (!lease.managedCopy.empty()) DeleteFileW(lease.managedCopy.c_str());
    if (!lease.recoveryDirectory.empty() &&
        !RemoveDirectoryW(lease.recoveryDirectory.c_str())) {
        MoveFileExW(lease.originalCopy.c_str(), nullptr,
                    MOVEFILE_DELAY_UNTIL_REBOOT);
        MoveFileExW(lease.managedCopy.c_str(), nullptr,
                    MOVEFILE_DELAY_UNTIL_REBOOT);
        MoveFileExW(lease.recoveryDirectory.c_str(), nullptr,
                    MOVEFILE_DELAY_UNTIL_REBOOT);
    }
    if (error) error->clear();
    return true;
}

bool recoverInterruptedSidecarLease(const PortablePaths &paths,
                                    std::wstring *error) {
    SidecarLease lease;
    lease.journal = joinPath(paths.configDirectory, kJournalName);
    if (!regularFile(lease.journal)) {
        if (error) error->clear();
        return true;
    }
    lease.tableIni = journalValue(lease.journal, L"TableIni");
    lease.recoveryDirectory = journalValue(lease.journal, L"RecoveryDirectory");
    lease.originalCopy = journalValue(lease.journal, L"OriginalCopy");
    lease.managedCopy = journalValue(lease.journal, L"ManagedCopy");
    lease.port = static_cast<std::uint16_t>(GetPrivateProfileIntW(
        L"ManagedVpxSession", L"Port", 0, lease.journal.c_str()));
    return restoreSidecarLease(lease, error);
}

}  // namespace kiki::native::managed_vpx
