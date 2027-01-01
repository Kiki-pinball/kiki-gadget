#include "LibraryOnboarding.h"

#include "../../../platform/windows/StorageDirectory.h"

#include <algorithm>
#include <filesystem>
#include <cwchar>
#include <cwctype>

namespace kiki::native::library_onboarding {

std::wstring safeImportLeafName(const std::wstring &proposedName) {
    std::wstring value = proposedName;
    for (wchar_t &character : value) {
        if (wcschr(L"<>:\"/\\|?*", character) ||
            std::iswcntrl(character))
            character = L'-';
    }
    while (!value.empty() &&
           (value.back() == L' ' || value.back() == L'.'))
        value.pop_back();
    return value.empty() ? L"Imported Stern game" : value;
}

std::wstring tableKikiDirectory(const std::wstring &tableDirectory) {
    return joinPath(tableDirectory, L"kiki");
}

std::wstring tableImagesDirectory(const std::wstring &tableDirectory) {
    return joinPath(tableKikiDirectory(tableDirectory), L"images");
}

std::wstring tableStatesDirectory(const std::wstring &tableDirectory) {
    return joinPath(tableKikiDirectory(tableDirectory), L"states");
}

static std::wstring suggestedStorage(const std::filesystem::path &table, const wchar_t *kind,
                                     const std::wstring &preferredParent) {
    namespace fs = std::filesystem;
    return preferredParent.empty() ? (table / L"kiki" / kind).wstring() :
        (fs::path(preferredParent) / table.filename() / kind).wstring();
}

std::wstring plannedStorageDirectory(const std::wstring &tableDirectory, const wchar_t *kind,
                                     const std::wstring &preferredParent) {
    namespace fs = std::filesystem;
    const fs::path table(tableDirectory);
    const auto local = table / L"kiki" / kind;
    const DWORD attributes = GetFileAttributesW(local.c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES) {
        std::error_code ec;
        if (attributes & FILE_ATTRIBUTE_REPARSE_POINT) {
            const auto physical = physicalStoragePath(local, ec);
            return ec ? local.wstring() : physical.wstring();
        }
        if (!fs::is_empty(local, ec) || ec) return local.wstring();
    }
    return suggestedStorage(table, kind, preferredParent);
}

bool previewTableImport(const std::wstring &tableDirectory,
                     const std::wstring &landingLeaf,
                     TableImportPlan *plan, std::wstring *error, const std::wstring &imagesParent) {
    namespace fs = std::filesystem;
    if (plan) *plan = {};
    const auto reject = [&](const wchar_t *message) {
        if (error) *error = message;
        return false;
    };
    std::wstring text = tableDirectory;
    while (!text.empty() && std::iswspace(text.front())) text.erase(text.begin());
    while (!text.empty() && std::iswspace(text.back())) text.pop_back();
    fs::path folder = fs::path(text).lexically_normal();
    if (folder.filename().empty()) folder = folder.parent_path();
    if (!plan || text.empty() || !folder.is_absolute() || folder.relative_path().empty())
        return reject(L"Enter the full table-folder path, for example C:\\Tables\\Godzilla LE (Stern 2021).");
    for (const auto &part : folder.relative_path()) {
        const auto name = part.wstring();
        if (name.empty() || name.back() == L'.' || name.back() == L' ' ||
            name.find_first_of(L"<>:\"|?*\r\n\t") != std::wstring::npos)
            return reject(L"The table-folder path contains a name Windows cannot use.");
    }
    plan->tableDirectory = folder.wstring();
    plan->kikiDirectory = tableKikiDirectory(plan->tableDirectory);
    plan->gameDirectory = joinPath(suggestedStorage(folder, L"images", imagesParent),
                                   safeImportLeafName(landingLeaf));
    if (error) error->clear();
    return true;
}

bool planTableImport(const std::wstring &tableDirectory, const std::wstring &landingLeaf,
                     TableImportPlan *plan, std::wstring *error, const std::wstring &imagesParent) {
    namespace fs = std::filesystem;
    if (!previewTableImport(tableDirectory, landingLeaf, plan, error, imagesParent)) return false;
    const fs::path folder(plan->tableDirectory);
    const auto reject = [&](const wchar_t *message) {
        *plan = {};
        if (error) *error = message;
        return false;
    };
    std::error_code failure;
    const bool exists = fs::exists(folder, failure);
    if (failure) return reject(L"Windows could not inspect that table folder. Check the path and its drive.");
    if (exists && !fs::is_directory(folder, failure))
        return reject(L"A file already uses that path. Choose a table folder instead.");
    if (failure) return reject(L"Windows could not inspect that table folder.");
    plan->gameDirectory = joinPath(plannedStorageDirectory(plan->tableDirectory, L"images", imagesParent),
                                   safeImportLeafName(landingLeaf));
    plan->reusesTable = exists;
    if (error) error->clear();
    return true;
}

std::wstring tableImportSummary(const TableImportPlan &plan, bool romSet) {
    const std::wstring target = romSet
        ? L"Install one ROM set ZIP in\r\n" + std::filesystem::path(plan.gameDirectory).parent_path().wstring()
        : L"Install game files in\r\n" + plan.gameDirectory;
    return L"Table folder " + std::wstring(plan.reusesTable ? L"will be reused:" : L"will be created:") +
        L"\r\n" + plan.tableDirectory + L"\r\n\r\n" + target +
        L"\r\n\r\nExisting tables, scripts, saves and ROM versions stay in place. "
        L"After installation, you can choose which version to use.\r\n\r\nContinue?";
}

std::vector<std::wstring> installedRomChoices(const std::vector<std::wstring> &discovered,
                                              const std::wstring &selected) {
    const auto zip = [](const std::wstring &path) {
        return _wcsicmp(std::filesystem::path(path).extension().c_str(), L".zip") == 0;
    };
    if (!zip(selected) && std::none_of(discovered.begin(), discovered.end(), zip)) return {};
    auto choices = discovered;
    if (!selected.empty() && std::none_of(choices.begin(), choices.end(), [&](const auto &path) {
            return _wcsicmp(selected.c_str(), path.c_str()) == 0;
        }))
        choices.push_back(selected);
    return choices;
}

std::wstring romSelectionSummary(const RomSelectionReview &review) {
    namespace fs = std::filesystem;
    std::wstring text = L"Installed ROM: " + review.profile + L"\r\n" + review.root;
    if (!review.currentRoot.empty()) text += L"\r\n\r\nCurrent ROM: " + fs::path(review.currentRoot).filename().wstring();
    if (!review.table.empty()) {
        text += L"\r\n\r\nVPX table: " + fs::path(review.table).filename().wstring();
        if (review.spike2RomSet)
            return text + L"\r\n\r\nGadget uses this ROM for Run ROM and passes it to VPX for matching tables. Your table script stays unchanged.";
        if (_wcsicmp(review.scriptProfile.c_str(), review.profile.c_str()) == 0)
            text += L"\r\nIts script already requests this ROM version.";
        else {
            if (!review.scriptProfile.empty()) text += L"\r\nIts script currently requests " + review.scriptProfile + L".";
            else text += L"\r\nKiki could not determine the script's ROM version.";
            text += review.scriptPath.empty()
                ? L"\r\nOpen this table in VPX, open Script, and change its LoadKiki profile (or Controller.ProfileId) to " + review.profile + L"."
                : L"\r\nEdit " + review.scriptPath + L" and change the LoadKiki profile (or Controller.ProfileId) to " + review.profile + L".";
        }
    }
    return text + L"\r\n\r\nThis changes Gadget's Run ROM selection only. Table scripts and existing ROM files stay unchanged.";
}

std::wstring newTableImportDestination(const std::wstring &tablesRoot,
                                       const std::wstring &tableFolderName,
                                       const std::wstring &landingLeaf) {
    return joinPath(
        tableImagesDirectory(
            joinPath(tablesRoot, safeImportLeafName(tableFolderName))),
        safeImportLeafName(landingLeaf));
}

}  // namespace kiki::native::library_onboarding
