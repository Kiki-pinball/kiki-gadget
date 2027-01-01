#pragma once

#include "VpmuSetup.h"
#include "modules/game_import/archive/zip/ZipDetail.h"
#include <set>
#include <atomic>

namespace kiki::native::vpmu_setup {

inline std::wstring portableIni(const fs::path &player) {
    const auto path = player.parent_path() / L"Preferences" / L"VPinballX.ini";
    return regularFile(path.wstring()) ? path.wstring() : std::wstring();
}

inline std::wstring launchOptions(const fs::path &player) {
    const auto ini = portableIni(player);
    if (ini.empty()) return {};
    return L" -PrefPath \"" + fs::path(ini).parent_path().wstring() + L"\" -Ini \"" + ini + L"\"";
}

inline std::wstring buildSet(const fs::path &builder, const fs::path &source, const fs::path &stage,
                             const std::atomic<bool> &cancel) {
    if (!builder.is_absolute() || _wcsicmp(builder.filename().c_str(), L"VPMU.exe") ||
        !regularFile(builder.wstring())) return L"Choose VPMU.exe from your installed VPMU app.";
    std::wstring command = L"\"" + builder.wstring() + L"\" --build \"" + source.wstring() +
                           L"\" --out \"" + stage.wstring() + L"\"";
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(builder.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                        nullptr, builder.parent_path().c_str(), &startup, &process))
        return L"Could not start the VPMU ROM builder.";
    CloseHandle(process.hThread);
    while (WaitForSingleObject(process.hProcess, 100) == WAIT_TIMEOUT) {
        if (cancel.load()) {
            TerminateProcess(process.hProcess, 1);
            WaitForSingleObject(process.hProcess, 5000);
            break;
        }
    }
    DWORD exitCode = 1;
    GetExitCodeProcess(process.hProcess, &exitCode);
    CloseHandle(process.hProcess);
    if (cancel.load()) return L"Cancelled";
    return exitCode == 0 ? L"" : L"VPMU could not build this set. Check the game version in the VPMU app.";
}

inline DWORD CALLBACK copyProgress(LARGE_INTEGER, LARGE_INTEGER, LARGE_INTEGER, LARGE_INTEGER,
        DWORD, DWORD, HANDLE, HANDLE, LPVOID data) {
    return static_cast<const std::atomic<bool> *>(data)->load() ? PROGRESS_CANCEL : PROGRESS_CONTINUE;
}

// Check the stored set layout before copying a potentially multi-GB file.
// The installed VPMU app owns version-specific ROM definitions and CRCs.
inline std::wstring checkSet(const fs::path &path) {
    zip::detail::Reader reader;
    std::vector<zip::detail::Member> members;
    std::wstring error;
    if (!reader.open(path.wstring(), &error) || !zip::detail::readMembers(reader, &members, &error))
        return L"Cannot read the set. " + error;
    bool game = false;
    std::set<std::string> names;
    for (const auto &entry : members) {
        std::wstring ignored;
        bool directory = false;
        if (!zip::detail::safeMemberPath(L"C:\\rom", entry.name, &ignored, &directory, &error))
            return error;
        if ((entry.flags & 1) || entry.method || entry.compressed != entry.uncompressed ||
            entry.localOffset >= reader.size() || entry.uncompressed > reader.size() - entry.localOffset ||
            ((entry.madeBy >> 8) == 3 && ((entry.external >> 16) & 0170000) == 0120000) ||
            !names.insert(entry.name).second)
            return L"Use the original, uncompressed ZIP from the VPMU ROM builder.";
        if (directory || !entry.uncompressed) continue;
        if (!_wcsicmp(fs::path(wide(entry.name)).extension().c_str(), L".vpx"))
            return L"This ZIP contains a table. Choose the ROM set instead.";
        if (entry.name == "game" || entry.name.rfind("root/", 0) == 0) game = true;
    }
    return game ? L"" : L"This ZIP does not contain a VPMU game. Check the set in the VPMU app.";
}

// Stage on the destination volume, including when the ROM folder is a link.
inline std::wstring installSet(const fs::path &folder, const std::string &set, const fs::path &source,
                               const fs::path &builder, const std::atomic<bool> &cancel) {
    if (!table_script::validRomName(set) || !folder.is_absolute() ||
        !source.is_absolute() || !regularFile(source.wstring())) return L"Choose a ROM folder and an existing game file.";
    const auto name = wide(set) + L".zip";
    if (builder.empty() && _wcsicmp(source.filename().c_str(), name.c_str())) return L"This table requires " + name;
    const auto target = folder / name;
    if (fs::exists(target)) return L"Already installed. No files were changed.\r\n" + target.wstring();
    if (cancel.load()) return L"Cancelled";
    if (builder.empty()) {
        const auto error = checkSet(source);
        if (!error.empty()) return error;
    }
    std::error_code ec;
    const bool created = fs::create_directories(folder, ec);
    if (ec) return L"Could not open the VPMU ROM folder. " + folder.wstring();
    const auto stage = folder / (L".vpmu-" + std::to_wstring(GetCurrentProcessId()) +
                               L"-" + std::to_wstring(GetTickCount64()));
    if (!fs::create_directory(stage, ec)) {
        if (created) fs::remove(folder, ec);
        return L"Could not create a working folder in " + folder.wstring();
    }
    struct Cleanup {
        fs::path dir;
        bool removeEmptyFolder;
        ~Cleanup() {
            std::error_code ignored;
            fs::remove_all(dir, ignored);
            if (removeEmptyFolder) fs::remove(dir.parent_path(), ignored);
        }
    } cleanup{stage, created};
    const auto zipPath = stage / name;
    if (!builder.empty()) {
        auto error = buildSet(builder, source, stage, cancel);
        if (!error.empty()) return error;
    } else if (!CopyFileExW(source.c_str(), zipPath.c_str(), copyProgress,
                            const_cast<std::atomic<bool> *>(&cancel), nullptr, COPY_FILE_FAIL_IF_EXISTS)) {
        return cancel.load() ? L"Cancelled" : L"Copy failed. Check free space and access to the ROM folder.";
    }
    if (!fs::is_regular_file(fs::symlink_status(zipPath, ec)))
        return L"VPMU did not produce " + name + L". Check the table's game and code version.";
    const auto problem = checkSet(zipPath);
    if (!problem.empty()) return problem;
    if (cancel.load()) return L"Cancelled";
    if (!MoveFileExW(zipPath.c_str(), target.c_str(), MOVEFILE_WRITE_THROUGH))
        return L"Could not install " + name + L". No existing files were replaced.";
    cleanup.removeEmptyFolder = false;
    return {};
}
} // namespace kiki::native::vpmu_setup
