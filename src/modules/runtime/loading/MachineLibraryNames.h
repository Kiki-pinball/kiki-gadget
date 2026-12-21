#pragma once

#include "../../../core/ProductEdition.h"

#include <filesystem>
#include <string>

namespace kiki::native::machine_libraries {

inline constexpr const wchar_t *runtime = kiki::product::wideRuntime;
inline constexpr const wchar_t *hostNames[] = {
    runtime,
};

inline bool isLibraryFile(const std::filesystem::path &path) {
    std::error_code error;
    return std::filesystem::is_regular_file(path, error);
}

inline const wchar_t *pluginName(const std::filesystem::path &directory) {
    (void)directory;
    return kiki::product::edition.widePlugin;
}

inline std::filesystem::path pluginPath(const std::filesystem::path &directory) {
    return directory / pluginName(directory);
}

inline std::wstring inDirectory(const std::filesystem::path &directory) {
    for (const auto *name : hostNames)
        if (isLibraryFile(directory / name)) return (directory / name).wstring();
    return (directory / runtime).wstring();
}

// Upgrade only known legacy selections in the same installation.
inline std::wstring migratedSelection(const std::wstring &selection) {
    return selection;
}

// The ABI v9 runtime already selected Dynarmic by platform before the DLL
// rename. Only the older dispatcher and its engine need the legacy default.
inline bool usesPlatformCpu(const std::filesystem::path &path) {
    const auto name = path.filename().wstring();
    return _wcsicmp(name.c_str(), runtime) == 0;
}

inline std::filesystem::path engineInDirectory(const std::filesystem::path &directory) {
    const std::filesystem::path host(inDirectory(directory));
    return host;
}

}  // namespace kiki::native::machine_libraries
