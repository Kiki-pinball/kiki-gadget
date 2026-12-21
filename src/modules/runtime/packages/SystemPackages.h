#pragma once
#include <filesystem>
#include <string>

namespace kiki::native::systems {
struct Package {
    std::filesystem::path directory;
    std::string system, buildId, previousBuild;
    unsigned capabilities = 0;
};
// Private system-package v1: immutable content directories and an atomic
// selection pointer. Does not install/replace the application's Stern runtime.
bool inspect(const std::filesystem::path &directory, Package *package, std::wstring *error);
// Only a requested, pinned update may repair an existing target. The selected
// build must still match the one observed before the download.
bool stage(const std::filesystem::path &archive, const std::filesystem::path &store,
           Package *package, std::wstring *error, const std::string &publishedBuild = {},
           const std::string &repairSelection = {});
bool activate(const std::filesystem::path &store, const std::string &buildId, std::wstring *error);
// Automatic refresh: compare the selection under the activation lock. A valid
// selection made since expectedBuild was observed is preserved successfully.
// An empty expectedBuild means the caller observed no selected package.
bool activateIfSelected(const std::filesystem::path &store, const std::string &buildId,
                        const std::string &expectedBuild, std::wstring *error);
bool rollback(const std::filesystem::path &store, std::wstring *error);
bool selected(const std::filesystem::path &store, Package *package, std::wstring *error);
// Resolve a table's game and saves against the selected VPX installation.
// The old binding is never a source of executables or session output paths.
bool prepareRegisteredTableLaunch(const std::filesystem::path &store, const std::filesystem::path &table,
    const std::filesystem::path &systemsRoot, std::filesystem::path *record, std::wstring *error);
// Resolve one installed package and record a private, exact-game launch. All
// caller-owned paths are explicit; never discover another emulator's files.
bool prepareLaunch(const std::filesystem::path &store, const std::filesystem::path &python,
                   const std::filesystem::path &game, const std::filesystem::path &manifest,
                   const std::filesystem::path &state, const std::filesystem::path &run,
                   std::filesystem::path *record, std::wstring *error);
}
