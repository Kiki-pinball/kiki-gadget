#pragma once

#include "VpxDownload.h"
#include "modules/game_import/archive/zip/Zip.h"
#include <algorithm>
#include <atomic>
#include <set>
#include <windows.h>

namespace kiki::native::table_package {
namespace fs = std::filesystem;
using Members = std::vector<zip::ArchiveMember>;

struct File {
    std::string member;
    fs::path name;
};
using Plan = std::vector<File>;

inline bool matches(const fs::path &a, const fs::path &b) {
    return !_wcsicmp(a.c_str(), b.c_str());
}

inline bool tableEntry(const zip::ArchiveMember &entry) {
    return !entry.directory && entry.name.find("__MACOSX") == std::string::npos &&
        vps_import::memberFileName(entry.name).rfind(L"._", 0) != 0 &&
        matches(fs::path(vps_import::memberFileName(entry.name)).extension(), L".vpx");
}

// Keep only the selected table and its adjacent display files. A single
// unmatched backglass can accompany a single table (some ZIPs name it by game).
inline Plan plan(const Members &members, const std::string &selected) {
    const auto table = fs::path(vps_import::memberFileName(selected));
    if (!matches(table.extension(), L".vpx") || !vps_import::folderProblem(table.wstring()).empty())
        return {};
    const auto parent = selected.substr(0, selected.find_last_of("/\\") + 1);
    const auto single = std::count_if(members.begin(), members.end(), tableEntry) == 1;
    Plan files;
    std::set<std::wstring> names;
    std::vector<File> otherGlass;
    bool hasGlass = false;
    for (const auto &entry : members) {
        if (entry.directory || entry.name.substr(0, entry.name.find_last_of("/\\") + 1) != parent) continue;
        const fs::path leaf(vps_import::memberFileName(entry.name));
        auto ext = leaf.extension().wstring();
        std::transform(ext.begin(), ext.end(), ext.begin(), towlower);
        const bool isTable = entry.name == selected;
        const bool glass = ext == L".directb2s" || ext == L".b2spro";
        if (!isTable && !glass && ext != L".ini" && ext != L".nix" && ext != L".pov" && ext != L".res")
            continue;
        if (!matches(leaf.stem(), table.stem()) && (!single || !glass || leaf.wstring().rfind(L"._", 0) == 0)) continue;
        if (entry.symbolicLink || !entry.uncompressedBytes ||
            entry.uncompressedBytes > (isTable ? 1024ULL : glass ? 512ULL : 4ULL) * 1024 * 1024)
            return {};
        if (!matches(leaf.stem(), table.stem())) {
            otherGlass.push_back({entry.name, fs::path(table).replace_extension(ext)});
            continue;
        }
        if (!names.insert(ext).second) return {};
        if (isTable) files.insert(files.begin(), {entry.name, table});
        else files.push_back({entry.name, fs::path(table).replace_extension(ext)});
        hasGlass |= glass;
    }
    if (files.empty() || files.front().member != selected) return {};
    if (!hasGlass && otherGlass.size() == 1) files.push_back(otherGlass.front());
    return files;
}

inline std::wstring install(const fs::path &source, const Plan &files, const fs::path &destination,
                          const std::atomic<bool> &cancel) {
    if (files.empty() || fs::exists(destination)) return L"Choose a new folder for this table.";
    const auto stage = destination.parent_path() / (L".table-" + std::to_wstring(GetCurrentProcessId()) +
                                                    L"-" + std::to_wstring(GetTickCount64()));
    std::error_code ec;
    if (!fs::create_directory(stage, ec)) return L"Could not stage the table in the selected folder.";
    struct Cleanup {
        fs::path dir;
        ~Cleanup() { std::error_code ignored; if (!dir.empty()) fs::remove_all(dir, ignored); }
    } cleanup{stage};
    // Disallow writes and replacement between rechecking and reading members.
    struct Lock {
        HANDLE file;
        ~Lock() { if (file != INVALID_HANDLE_VALUE) CloseHandle(file); }
    } lock{CreateFileW(source.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr)};
    Members members;
    std::wstring error;
    if (lock.file == INVALID_HANDLE_VALUE || !zip::inspectArchive(source.wstring(), &members, &error))
        return L"Could not reopen the table ZIP. " + error;
    const auto checked = plan(members, files.front().member);
    if (checked.size() != files.size()) return L"The ZIP changed. Choose it again.";
    for (size_t i = 0; i < checked.size(); ++i) {
        if (cancel.load()) return L"Cancelled";
        const auto &file = checked[i];
        if (file.member != files[i].member || file.name != files[i].name)
            return L"The ZIP changed. Choose it again.";
        if (!zip::extractNamedMember(source.wstring(), file.member, (stage / file.name).wstring(), &error))
            return error.empty() ? L"Table extraction failed." : error;
    }
    if (!vps_import::isVpx((stage / files.front().name).wstring()))
        return L"The selected file is not a readable VPX table.";
    if (cancel.load()) return L"Cancelled";
    if (!MoveFileExW(stage.c_str(), destination.c_str(), MOVEFILE_WRITE_THROUGH))
        return L"Could not install the table. Choose a new, writable folder.";
    cleanup.dir.clear();
    return {};
}
} // namespace kiki::native::table_package
