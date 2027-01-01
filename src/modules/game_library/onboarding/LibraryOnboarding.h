#pragma once

#include <string>
#include <vector>

namespace kiki::native::library_onboarding {

// One Windows-safe path segment for an import destination; never empty.
std::wstring safeImportLeafName(const std::wstring &proposedName);

// <tableDirectory>\kiki — Gadget-owned metadata and storage for one table.
std::wstring tableKikiDirectory(const std::wstring &tableDirectory);

// The images folder holds ROM sets, existing extractions and native packages.
std::wstring tableImagesDirectory(const std::wstring &tableDirectory);

// <tableDirectory>\kiki\states — writable runtime state, separated by game
// identity and version beneath this directory.
std::wstring tableStatesDirectory(const std::wstring &tableDirectory);

std::wstring plannedStorageDirectory(const std::wstring &tableDirectory, const wchar_t *kind,
                                     const std::wstring &preferredParent);

struct TableImportPlan {
    std::wstring tableDirectory;
    std::wstring kikiDirectory;
    std::wstring gameDirectory;
    bool reusesTable = false;
};

// Lexical suggestion only. Opening setup and editing paths must not probe drives.
bool previewTableImport(const std::wstring &tableDirectory, const std::wstring &landingLeaf,
                        TableImportPlan *plan, std::wstring *error, const std::wstring &imagesParent);

// The supplied path is the exact table folder, never a parent to which a
// catalog name should be appended. Planning does not create or change files.
bool planTableImport(const std::wstring &tableDirectory,
                     const std::wstring &landingLeaf,
                     TableImportPlan *plan, std::wstring *error = nullptr,
                     const std::wstring &imagesParent = {});
// A SPIKE install writes one ZIP in the images folder. A native package
// has its own destination directory.
std::wstring tableImportSummary(const TableImportPlan &plan, bool romSet = true);

// When a ZIP is present the folder picker alone cannot reach every version.
// An empty list means the existing folder picker is sufficient.
std::vector<std::wstring> installedRomChoices(const std::vector<std::wstring> &discovered,
                                              const std::wstring &selected);

struct RomSelectionReview {
    std::wstring profile, root, currentRoot, table, scriptProfile, scriptPath;
    bool spike2RomSet = false;
};
std::wstring romSelectionSummary(const RomSelectionReview &review);

// Plan a safe path under images. A ROM set supplies its own filename.
std::wstring newTableImportDestination(const std::wstring &tablesRoot,
                                       const std::wstring &tableFolderName,
                                       const std::wstring &landingLeaf);

}  // namespace kiki::native::library_onboarding
