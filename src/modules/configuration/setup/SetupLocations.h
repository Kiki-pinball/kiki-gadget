#pragma once

#include "../../../platform/windows/PortableEnvironment.h"

#include <string>
#include <vector>

namespace kiki::native::setup_selections {

enum class PrimaryAction { GuidedSetup, AttentionNeeded, AddGame };

inline PrimaryAction primaryAction(bool vpxWasSelected, bool vpxAvailable,
                                   bool supportReady) {
    if (!vpxWasSelected) return PrimaryAction::GuidedSetup;
    if (!vpxAvailable) return PrimaryAction::AttentionNeeded;
    return supportReady ? PrimaryAction::AddGame : PrimaryAction::GuidedSetup;
}

inline const wchar_t *primaryActionLabel(PrimaryAction action) {
    switch (action) {
        case PrimaryAction::GuidedSetup: return L"Guided Setup";
        case PrimaryAction::AttentionNeeded: return L"VPX Attention Needed";
        default: return L"Add Game";
    }
}

struct Locations {
    std::wstring selectedVpxExecutable;
    std::wstring selectedTablesDirectory;
    std::wstring selectedRuntimeLibrary;

    bool vpxWasSelected() const { return !selectedVpxExecutable.empty(); }
    bool tablesDirectoryWasSelected() const {
        return !selectedTablesDirectory.empty();
    }
    bool runtimeWasSelected() const { return !selectedRuntimeLibrary.empty(); }
};

bool loadOrMigrateFromLegacySettings(
    const PortablePaths &paths, const std::wstring &legacyVpxExecutable,
    const std::wstring &legacyTablesDirectory,
    const std::wstring &legacyRuntimeLibrary, Locations *locations,
    std::wstring *error = nullptr);

bool save(const PortablePaths &paths, const Locations &locations,
          std::wstring *error = nullptr);

std::vector<std::wstring> vpxExecutableCandidatesForConfiguredUse(
    const Locations &locations);

std::vector<std::wstring> vpxExecutableCandidatesForGuidedSetup(
    const PortablePaths &paths, const Locations &locations);

std::wstring selectedVpxRuntimeLibraryCandidate(
    const Locations &locations);

std::vector<std::wstring> runtimeLibraryCandidatesForConfiguredUse(
    const PortablePaths &paths, const Locations &locations);

}  // namespace kiki::native::setup_selections
