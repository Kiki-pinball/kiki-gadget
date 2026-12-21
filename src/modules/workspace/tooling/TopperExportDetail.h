#pragma once

#include "TopperLayoutExport.h"

#include <filesystem>
#include <fstream>
#include <string>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

// Internals shared by the derived topper export and the curated
// presentation passthrough.
namespace kiki::native::topper_export::detail {

inline bool writeWholeFile(const std::filesystem::path &target,
                           const std::string &bytes, std::wstring *error) {
    const std::filesystem::path temporary = target.wstring() + L".tmp";
    {
        std::ofstream output(temporary,
                             std::ios::binary | std::ios::trunc);
        output.write(bytes.data(),
                     static_cast<std::streamsize>(bytes.size()));
        if (!output) {
            if (error) *error = L"Could not write " + temporary.wstring();
            return false;
        }
    }
    if (!MoveFileExW(temporary.wstring().c_str(), target.wstring().c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(temporary.wstring().c_str());
        if (error) *error = L"Could not place " + target.wstring();
        return false;
    }
    return true;
}

/* Installs a bundle's hand-authored topper presentation when it has
 * one. *handled reports whether the bundle carries a presentation at all; the
 * return value is success. A present-but-broken presentation fails rather than
 * falling back, so curated artwork gets fixed instead of silently replaced
 * by grid-derived output. */
bool exportPresentation(const playfield_bundles::Provider &provider,
                        const std::string &model,
                        const std::wstring &outputDirectory,
                        ExportedTopper *exported, std::wstring *error,
                        bool *handled);

}  // namespace kiki::native::topper_export::detail
