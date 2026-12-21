#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "SetupLocations.h"
#include "../../runtime/loading/MachineLibraryNames.h"

#include <algorithm>
#include <array>

namespace kiki::native::setup_selections {
namespace {

constexpr wchar_t kSection[] = L"setup";
constexpr wchar_t kSchemaVersion[] = L"1";

std::wstring read(const PortablePaths &paths, const wchar_t *key,
                  const std::wstring &fallback = {}) {
    std::array<wchar_t, 32768> buffer{};
    const DWORD length = GetPrivateProfileStringW(
        kSection, key, fallback.c_str(), buffer.data(),
        static_cast<DWORD>(buffer.size()), paths.configFile.c_str());
    return std::wstring(buffer.data(), length);
}

bool write(const PortablePaths &paths, const wchar_t *key,
           const std::wstring &value, std::wstring *error) {
    if (WritePrivateProfileStringW(kSection, key, value.c_str(),
                                   paths.configFile.c_str()))
        return true;
    if (error)
        *error = L"Cannot save the shared setup selection '" +
                 std::wstring(key) + L"': " + windowsError(GetLastError());
    return false;
}

}  // namespace

bool save(const PortablePaths &paths, const Locations &locations,
          std::wstring *error) {
    return write(paths, L"schema_version", kSchemaVersion, error) &&
           write(paths, L"vpx_executable", locations.selectedVpxExecutable,
                 error) &&
           write(paths, L"tables_directory",
                 locations.selectedTablesDirectory, error) &&
           write(paths, L"runtime_library", locations.selectedRuntimeLibrary,
                 error);
}

bool loadOrMigrateFromLegacySettings(
    const PortablePaths &paths, const std::wstring &legacyVpxExecutable,
    const std::wstring &legacyTablesDirectory,
    const std::wstring &legacyRuntimeLibrary, Locations *locations,
    std::wstring *error) {
    if (!locations) {
        if (error) *error = L"Shared setup selections destination is missing.";
        return false;
    }

    if (read(paths, L"schema_version").empty()) {
        locations->selectedVpxExecutable = legacyVpxExecutable;
        locations->selectedTablesDirectory = legacyTablesDirectory;
        locations->selectedRuntimeLibrary = legacyRuntimeLibrary;
        return save(paths, *locations, error);
    }

    locations->selectedVpxExecutable = read(paths, L"vpx_executable");
    locations->selectedTablesDirectory = read(paths, L"tables_directory");
    locations->selectedRuntimeLibrary = read(paths, L"runtime_library");
    if (error) error->clear();
    return true;
}

std::vector<std::wstring> vpxExecutableCandidatesForConfiguredUse(
    const Locations &locations) {
    if (locations.selectedVpxExecutable.empty()) return {};
    return {locations.selectedVpxExecutable};
}

std::vector<std::wstring> vpxExecutableCandidatesForGuidedSetup(
    const PortablePaths &paths, const Locations &locations) {
    std::vector<std::wstring> candidates =
        vpxExecutableCandidatesForConfiguredUse(locations);
    if (!locations.selectedTablesDirectory.empty()) {
        const std::wstring parent =
            directoryOf(locations.selectedTablesDirectory);
        candidates.push_back(joinPath(parent, L"VPinballX_BGFX64.exe"));
        candidates.push_back(joinPath(parent, L"VPinballX_GL64.exe"));
        candidates.push_back(joinPath(parent, L"VPinballX64.exe"));
        candidates.push_back(joinPath(parent, L"VPinballX.exe"));
    }
    candidates.push_back(joinPath(
        joinPath(paths.dataRoot, L"runtimes\\vpx-10.9.0"),
        L"VPinballX_BGFX64.exe"));
    candidates.push_back(
        joinPath(paths.applicationDirectory, L"VPinballX_BGFX64.exe"));
    return candidates;
}

std::wstring selectedVpxRuntimeLibraryCandidate(
    const Locations &locations) {
    if (locations.selectedVpxExecutable.empty()) return {};
    return joinPath(
        joinPath(directoryOf(locations.selectedVpxExecutable),
                 L"plugins\\kiki"),
        machine_libraries::runtime);
}

std::vector<std::wstring> runtimeLibraryCandidatesForConfiguredUse(
    const PortablePaths &paths, const Locations &locations) {
    std::vector<std::wstring> candidates;
    const auto appendDistinct = [&](const std::wstring &candidate) {
        if (candidate.empty()) return;
        const auto duplicate = std::find_if(
            candidates.begin(), candidates.end(),
            [&](const std::wstring &existing) {
                return _wcsicmp(existing.c_str(), candidate.c_str()) == 0;
            });
        if (duplicate == candidates.end()) candidates.push_back(candidate);
    };
    appendDistinct(machine_libraries::migratedSelection(locations.selectedRuntimeLibrary));
    appendDistinct(selectedVpxRuntimeLibraryCandidate(locations));
    for (const wchar_t *name : machine_libraries::hostNames) {
        if (!locations.selectedVpxExecutable.empty())
            appendDistinct(joinPath(joinPath(directoryOf(locations.selectedVpxExecutable), L"plugins\\kiki"), name));
        appendDistinct(joinPath(paths.applicationDirectory, name));
        appendDistinct(joinPath(directoryOf(paths.applicationDirectory), name));
    }
    return candidates;
}

}  // namespace kiki::native::setup_selections
