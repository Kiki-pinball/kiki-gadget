#pragma once

#include <filesystem>
#include <string>

namespace kiki::gadget_app {

struct GamePreparationSource {
    std::wstring directory, profile, tableFile, romRoot, sidecar;
    bool artwork = false;
};

inline std::wstring gamePreparationIdentity(const GamePreparationSource &source) {
    std::wstring key;
    const auto append = [&key](const std::wstring &part) {
        key += std::to_wstring(part.size()) + L":" + part;
    };
    for (const auto &value : {source.directory, source.profile, source.tableFile,
                              source.romRoot, source.sidecar}) append(value);
    append(source.artwork ? L"artwork" : L"no-artwork");
    // This is an invalidation token, not verification. Contents and save
    // preparation are read on the worker; launch still validates its inputs.
    for (const auto &path : {source.tableFile, source.sidecar}) {
        std::error_code error;
        const auto size = std::filesystem::file_size(path, error);
        if (error) { append(L"unavailable"); continue; }
        append(std::to_wstring(size));
        const auto modified = std::filesystem::last_write_time(path, error);
        append(error ? L"unavailable" : std::to_wstring(modified.time_since_epoch().count()));
    }
    return key;
}

} // namespace kiki::gadget_app
