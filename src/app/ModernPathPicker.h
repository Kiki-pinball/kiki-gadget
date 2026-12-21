#pragma once

#include "PathPicker.h"
#include "RuntimeSelectionDetail.h"

#include <iterator>
#include <shlobj.h>
#include <shobjidl.h>
#include <utility>

namespace kiki::gadget_app::runtime_selection_detail {

struct PickerAttempt {
    AttemptOutcome outcome = AttemptOutcome::Failed;
    std::wstring path;
    unsigned long error = 0;
};

// Lands the modern dialog on the picker's folder; a folder that cannot be
// resolved leaves the dialog on Windows' own memory rather than failing.
inline void startModernDialogIn(IFileOpenDialog *dialog, const std::wstring &startIn) {
    if (startIn.empty()) return;
    IShellItem *folder = nullptr;
    if (SUCCEEDED(SHCreateItemFromParsingName(startIn.c_str(), nullptr,
                                              IID_PPV_ARGS(&folder))) &&
        folder) {
        dialog->SetFolder(folder);
        folder->Release();
    }
}

inline PickerAttempt chooseModernPath(HWND owner, bool directory,
                                      const wchar_t *title,
                                      const PathPicker &picker) {
    IFileOpenDialog *dialog = nullptr;
    HRESULT result = CoCreateInstance(CLSID_FileOpenDialog, nullptr,
                                      CLSCTX_INPROC_SERVER,
                                      IID_PPV_ARGS(&dialog));
    if (FAILED(result))
        return {AttemptOutcome::Failed, {},
                static_cast<unsigned long>(result)};
    DWORD options = 0;
    result = dialog->GetOptions(&options);
    if (SUCCEEDED(result)) {
        options |= FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST;
        options |= directory ? FOS_PICKFOLDERS : FOS_FILEMUSTEXIST;
        result = dialog->SetOptions(options);
    }
    if (SUCCEEDED(result) && title && *title) result = dialog->SetTitle(title);
    if (SUCCEEDED(result) && !directory && picker.filterPattern) {
        const COMDLG_FILTERSPEC filters[] = {
            {picker.filterLabel ? picker.filterLabel : picker.filterPattern,
             picker.filterPattern},
            {L"All files", L"*.*"}};
        result = dialog->SetFileTypes(
            static_cast<UINT>(std::size(filters)), filters);
    }
    if (SUCCEEDED(result)) startModernDialogIn(dialog, picker.startIn);
    if (SUCCEEDED(result)) result = dialog->Show(owner);
    const AttemptOutcome shown =
        runtime_selection_detail::modernDialogOutcome(result);
    if (shown != AttemptOutcome::Selected) {
        dialog->Release();
        return {shown, {}, static_cast<unsigned long>(result)};
    }

    IShellItem *item = nullptr;
    result = dialog->GetResult(&item);
    std::wstring path;
    if (SUCCEEDED(result)) {
        PWSTR selected = nullptr;
        result = item->GetDisplayName(SIGDN_FILESYSPATH, &selected);
        if (SUCCEEDED(result)) {
            path = selected;
            CoTaskMemFree(selected);
        }
        item->Release();
    }
    dialog->Release();
    if (FAILED(result) || path.empty())
        return {AttemptOutcome::Failed, {},
                static_cast<unsigned long>(FAILED(result) ? result : E_FAIL)};
    return {AttemptOutcome::Selected, std::move(path), 0};
}

}  // namespace kiki::gadget_app::runtime_selection_detail
