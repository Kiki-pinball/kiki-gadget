#include "SternSetupWindowDetail.h"

#include "platform/windows/dialogs/Notice.h"
#include "modules/game_import/archive/rom_set/RomSet.h"
#include "modules/game_import/extraction/RomSetInstallation.h"

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <utility>

namespace kiki::native::stern::detail {
namespace {

// A relative entry is always a child of the table shown above it. A storage
// preference or a junction can put the actual images on a different drive.
void describeDestination(HWND window, const library_onboarding::TableImportPlan &plan,
                         const Context &context) {
    namespace fs = std::filesystem;
    const fs::path game(plan.gameDirectory);
    const auto images = game.parent_path();
    const auto relative = images.lexically_relative(plan.tableDirectory);
    const bool local = !relative.empty() && relative != L"." && *relative.begin() != L"..";
    const auto base = context.review && local && !context.fullPaths ? relative : images;
    const auto set = [window](int id, const std::wstring &value) {
        tool_chrome::setTextIfChanged(GetDlgItem(window, id), value.c_str());
    };
    set(kPreviewLabel, context.romSet ? L"ROM set folder" : L"Game files folder");
    set(kDestinationPreview, (context.romSet ? base : base / game.filename()).wstring());
    if (!context.review) return;
    ShowWindow(GetDlgItem(window, kPathFormat), local ? SW_SHOWNA : SW_HIDE);
    set(kPathFormat, context.fullPaths ? L"Show short paths" : L"Show full paths");
    set(kReviewTableLabel, plan.reusesTable ? L"Existing table folder" : L"New table folder");
    set(kReviewTable, plan.tableDirectory);
}

void showInstallFolder(library_onboarding::TableImportPlan &plan, const Context &context, bool review) {
    if (!context.spike2) return;
    namespace fs = std::filesystem;
    const fs::path source(context.sourcePath);
    std::error_code ec;
    if (review && fs::equivalent(source.parent_path(), fs::path(plan.gameDirectory).parent_path(), ec) &&
        rom_set::inspectRomSet(context.sourcePath, nullptr, nullptr)) {
        plan.gameDirectory = context.sourcePath;
        return;
    }
    plan.gameDirectory = (fs::path(plan.tableDirectory) / rom_set_install::spike2TableRoms / context.landingLeaf).wstring();
}

void accept(HWND window, Context &context, std::wstring name, std::wstring directory = {}) {
    auto accepted = std::move(context.accepted);
    DestroyWindow(window);
    accepted(std::move(name), std::move(directory));
}

void acceptDestination(HWND window, Context &context) {
    const auto &directory = context.review->tableDirectory;
    accept(window, context, std::filesystem::path(directory).filename().wstring(), directory);
}

}  // namespace

std::wstring controlText(HWND control) {
    const int length = GetWindowTextLengthW(control);
    if (length <= 0) return {};
    std::wstring text(static_cast<std::size_t>(length) + 1, L'\0');
    GetWindowTextW(control, text.data(), length + 1);
    text.resize(static_cast<std::size_t>(length));
    return text;
}

bool containsNonWhitespace(std::wstring_view value) {
    return std::any_of(value.begin(), value.end(),
                       [](wchar_t character) {
                           return !std::iswspace(character);
                       });
}

void updateUseThisNameButton(HWND window, Context *context) {
    if (!context) return;
    const std::wstring folder = controlText(GetDlgItem(window, kFolderName));
    EnableWindow(GetDlgItem(window, IDOK),
                 (context->offerDestination || context->selected) && containsNonWhitespace(folder));
}

void updateDestinationPreview(HWND window, Context *context) {
    if (!context || !context->offerDestination) return;
    if (context->review) {
        describeDestination(window, *context->review, *context);
        return;
    }
    const auto folder = controlText(GetDlgItem(window, kFolderName));
    library_onboarding::TableImportPlan plan;
    std::wstring error;
    if (library_onboarding::previewTableImport(folder, context->landingLeaf, &plan,
                                            &error, context->imagesParent)) {
        showInstallFolder(plan, *context, false);
        describeDestination(window, plan, *context);
        return;
    }
    const bool empty = !containsNonWhitespace(folder);
    SetWindowTextW(GetDlgItem(window, kPreviewLabel), empty ? L"Game files" : L"Check the table folder");
    SetWindowTextW(GetDlgItem(window, kDestinationPreview),
                   empty ? L"Choose a table folder to see where the game files will go." : error.c_str());
}

void updateSelectedReleaseAndGeneratedFolderName(HWND window,
                                                 Context *context) {
    if (!context) return;
    const LRESULT selected = SendMessageW(
        GetDlgItem(window, kReleaseCombo), CB_GETCURSEL, 0, 0);
    context->selected = selected == CB_ERR || selected < 0 ||
                                static_cast<size_t>(selected) >= context->choices.size()
        ? nullptr : context->choices[static_cast<size_t>(selected)].release;
    if (context->selected) {
        const std::wstring generatedFolderName = folderName(*context->selected);
        HWND edit = GetDlgItem(window, kFolderName);
        if (context->offerDestination) {
            const std::wstring current = controlText(edit);
            const std::wstring generated = (std::filesystem::path(context->destinationParent) /
                                             generatedFolderName).wstring();
            if (current.empty() || current == context->generatedTableDirectory)
                SetWindowTextW(edit, generated.c_str());
            context->generatedTableDirectory = generated;
        } else {
            SetWindowTextW(edit, generatedFolderName.c_str());
        }
    }
    updateUseThisNameButton(window, context);
}

void replaceReleaseChoicesWithSearchResults(HWND window, Context *context) {
    if (!context || context->rebuildingChoices) return;
    HWND combo = GetDlgItem(window, kReleaseCombo);
    const std::wstring query = controlText(combo);
    context->rebuildingChoices = true;
    SendMessageW(combo, CB_RESETCONTENT, 0, 0);
    context->choices = searchReleases(query);
    for (const ReleaseSearchResult &choice : context->choices) {
        const std::wstring name = displayName(*choice.release);
        SendMessageW(combo, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(name.c_str()));
    }
    SetWindowTextW(combo, query.c_str());
    SendMessageW(combo, CB_SETEDITSEL, 0, MAKELPARAM(query.size(), query.size()));
    context->selected = nullptr;
    context->rebuildingChoices = false;
    updateUseThisNameButton(window, context);
    SendMessageW(combo, CB_SHOWDROPDOWN, TRUE, 0);
    InvalidateRect(combo, nullptr, TRUE);
}

bool handleCommand(HWND window, WPARAM wParam, Context *context) {
    const int id = LOWORD(wParam);
    if (context && context->review) {
        if (id == IDCANCEL) {
            context->review.reset();
            context->fullPaths = false;
            showSetupPage(window, *context);
        } else if (id == kPathFormat && HIWORD(wParam) == BN_CLICKED) {
            context->fullPaths = !context->fullPaths;
            updateDestinationPreview(window, context);
        } else if (id == IDOK && HIWORD(wParam) == BN_CLICKED) {
            acceptDestination(window, *context);
        }
        return true;
    }
    if (id == kReleaseCombo && HIWORD(wParam) == CBN_EDITCHANGE &&
        context && !context->rebuildingChoices) {
        replaceReleaseChoicesWithSearchResults(window, context);
        return true;
    }
    if (id == kReleaseCombo && HIWORD(wParam) == CBN_SELCHANGE &&
        context && !context->rebuildingChoices) {
        updateSelectedReleaseAndGeneratedFolderName(window, context);
        return true;
    }
    if (id == kFolderName && HIWORD(wParam) == EN_CHANGE) {
        updateUseThisNameButton(window, context);
        updateDestinationPreview(window, context);
        return true;
    }
    if (id == kChangeLocation && context && context->chooseTableDirectory) {
        const std::wstring chosen = context->chooseTableDirectory(
            window, controlText(GetDlgItem(window, kFolderName)));
        if (!chosen.empty())
            SetWindowTextW(GetDlgItem(window, kFolderName), chosen.c_str());
        return true;
    }
    if (id == IDOK && HIWORD(wParam) == BN_CLICKED &&
        context && (context->offerDestination || context->selected)) {
        const auto folder = controlText(GetDlgItem(window, kFolderName));
        if (!containsNonWhitespace(folder)) return true;
        if (context->offerDestination) {
            library_onboarding::TableImportPlan plan;
            std::wstring error;
            if (!library_onboarding::planTableImport(folder,
                    context->landingLeaf, &plan, &error, context->imagesParent)) {
                notice::show(window, error.c_str(), L"Check the table folder", MB_OK | MB_ICONWARNING);
                return true;
            }
            showInstallFolder(plan, *context, true);
            // Compare with the displayed preview, even if storage changed since it was drawn.
            const std::filesystem::path game(plan.gameDirectory);
            const auto destination = context->romSet ? game.parent_path() : game;
            const bool asShown = destination.wstring() == controlText(GetDlgItem(window, kDestinationPreview));
            context->review = std::move(plan);
            if (asShown && !context->nativeConfirmation) {
                acceptDestination(window, *context);
                return true;
            }
            if (context->nativeConfirmation) {
                const auto message = library_onboarding::tableImportSummary(*context->review, context->romSet);
                if (notice::show(window, message.c_str(), context->title(), MB_YESNO | MB_ICONQUESTION) == IDYES)
                    acceptDestination(window, *context);
                else
                    context->review.reset();
            } else {
                showSetupPage(window, *context);
            }
            return true;
        }
        accept(window, *context, folder);
        return true;
    }
    if (id == IDCANCEL) {
        DestroyWindow(window);
        return true;
    }
    return false;
}

}  // namespace kiki::native::stern::detail
