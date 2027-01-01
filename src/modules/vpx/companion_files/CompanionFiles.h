#pragma once

#include "DisplayLayout.h"

#include <array>
#include <cwctype>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace kiki::native::companion_files {

enum class Kind { Ini, ScoreView, Nixie, Backglass };
inline constexpr std::array kinds{Kind::Ini, Kind::ScoreView, Kind::Nixie, Kind::Backglass};
enum class Mode { Ask, Shared, PerTable, Leave };

inline Mode parseMode(std::wstring_view value) {
    if (value == L"shared") return Mode::Shared;
    if (value == L"table") return Mode::PerTable;
    if (value == L"leave") return Mode::Leave;
    return Mode::Ask;
}
inline const wchar_t *storedMode(Mode mode) {
    switch (mode) {
        case Mode::Shared: return L"shared";
        case Mode::PerTable: return L"table";
        case Mode::Leave: return L"leave";
        default: return L"ask";
    }
}
inline const wchar_t *extension(Kind kind) {
    switch (kind) {
        case Kind::Ini: return L".ini";
        case Kind::ScoreView: return L".scv";
        case Kind::Nixie: return L".nix";
        case Kind::Backglass: return L".directb2s";
    }
    return L"";
}
inline const wchar_t *description(Kind kind) {
    switch (kind) {
        case Kind::Ini: return L"Settings (INI)";
        case Kind::ScoreView: return L"ScoreView layout (SCV)";
        case Kind::Nixie: return L"Nixie layout (NIX)";
        case Kind::Backglass: return L"Backglass";
    }
    return L"";
}
inline bool samePath(const std::filesystem::path &a, const std::filesystem::path &b) {
    const auto left = a.lexically_normal().wstring();
    const auto right = b.lexically_normal().wstring();
    if (left.size() != right.size()) return false;
    for (size_t i = 0; i < left.size(); ++i)
        if (std::towlower(left[i]) != std::towlower(right[i])) return false;
    return true;
}
inline bool anotherTableInFolder(const std::filesystem::path &table,
                                 const std::vector<std::wstring> &versions,
                                 const std::filesystem::path &previous) {
    const auto other = [&](const std::filesystem::path &file) {
        return !file.empty() && !samePath(file, table) && samePath(file.parent_path(), table.parent_path());
    };
    if (other(previous)) return true;
    for (const auto &version : versions)
        if (other(version)) return true;
    return false;
}
inline std::filesystem::path namedPath(const std::filesystem::path &table, Kind kind,
                                      Mode mode = Mode::PerTable) {
    if (table.empty()) return {};
    if (mode != Mode::Shared) {
        auto path = table;
        return path.replace_extension(extension(kind));
    }
    const auto folder = table.parent_path();
    if (folder.filename().empty()) return {};
    auto name = folder.filename();
    // ScoreView replaces a folder's extension; VPX INI and B2S append theirs.
    // Match the host even for a folder such as "Table v1.2".
    if (kind == Kind::ScoreView) name.replace_extension(extension(kind));
    else name += extension(kind);
    return folder / name;
}
inline bool regularFile(const std::filesystem::path &path) {
    std::error_code error;
    return !path.empty() && std::filesystem::is_regular_file(path, error);
}
// Windows resolves file names without case sensitivity. ScoreView tries these
// candidates in the same order, continuing when the first contains no layouts.
inline std::filesystem::path existing(const std::filesystem::path &table, Kind kind) {
    for (const auto mode : {Mode::PerTable, Mode::Shared}) {
        const auto path = namedPath(table, kind, mode);
        if (regularFile(path)) return path;
    }
    return {};
}
inline std::filesystem::path destination(const std::filesystem::path &table, Kind kind,
                                        Mode mode = Mode::PerTable) {
    const auto effective = existing(table, kind);
    return effective.empty() ? namedPath(table, kind, mode) : effective;
}

inline bool folderNamesPreferred(const std::filesystem::path &table, Mode mode) {
    return mode == Mode::Shared || (mode == Mode::Ask && regularFile(namedPath(table, Kind::Ini, Mode::Shared)));
}

struct FolderPreference {
    std::wstring directory;
    Mode mode = Mode::Ask;
};
inline Mode preferredMode(std::wstring_view global,
                          const std::vector<FolderPreference> &folders,
                          const std::filesystem::path &table) {
    for (const auto &preference : folders)
        if (samePath(preference.directory, table.parent_path())) return preference.mode;
    return parseMode(global);
}

}  // namespace kiki::native::companion_files
