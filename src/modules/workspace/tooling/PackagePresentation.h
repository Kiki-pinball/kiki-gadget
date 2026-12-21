#pragma once
#include "PlayfieldBundleStore.h"
#include <filesystem>
#include <algorithm>
#include <stdexcept>
#include <windows.h>

namespace kiki::native::playfield_bundles {
// Called only after full native-package inventory verification. User-authored
// bundles take precedence; this seeds defaults without rewriting any of them.
inline bool installPackagePresentation(const std::filesystem::path &packageRoot,
        const std::filesystem::path &dataRoot, const std::string &model,
        std::wstring *error) {
    namespace fs = std::filesystem;
    try {
        if (model.empty() || !std::all_of(model.begin(), model.end(), [](char c) {
                return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'; }))
            throw std::runtime_error("Invalid presentation model");
        const auto source = packageRoot / "presentation" / model;
        if (!fs::exists(source)) return true;
        DirectoryProvider provider((packageRoot / "presentation").wstring());
        Store store(&provider, {});
        if (!store.bundleJson(model) || !store.artworkBytes(model, 0))
            throw std::runtime_error("Incomplete packaged playfield layout");
        const auto targetRoot = dataRoot / "playfield-layouts";
        fs::create_directories(targetRoot);
        const auto target = targetRoot / model;
        if (fs::exists(target)) return true;
        const auto stage = targetRoot / ("." + model + "-import-" +
            std::to_string(GetCurrentProcessId()) + "-" + std::to_string(GetTickCount64()));
        if (!fs::create_directory(stage)) throw std::runtime_error("Presentation staging directory exists");
        fs::copy(source, stage, fs::copy_options::recursive);
        // No replace-existing flag: another import or editor wins a race.
        if (!MoveFileExW(stage.c_str(), target.c_str(), MOVEFILE_WRITE_THROUGH))
            throw std::runtime_error("Cannot activate packaged playfield layout; staged files retained");
        return true;
    } catch (const std::exception &) {
        if (error) *error = L"The game was imported, but its bundled light layout could not be installed. Existing layouts were preserved.";
        return false;
    }
}
}
