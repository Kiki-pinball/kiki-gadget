#pragma once

#include "TopperManagerDialog.h"
#include "TopperManagerModel.h"
#include "modules/workspace/shell/ToolWindowChrome.h"

#include <vector>

/* Shared between the manager dialog's frame (TopperManagerDialog.cpp) and
 * its actions and row painting (TopperManagerDialogActions.cpp). */
namespace kiki::native::backglass::topper_manager {
namespace detail {

inline constexpr wchar_t kClassName[] = L"KikiTopperManagerDialog";
inline constexpr int kWidth = 720;
inline constexpr int kHeight = 440;
inline constexpr int kRowHeight = 52;

enum ControlId {
    IdList = 7301,
    IdNote,
    IdUse,
    IdAddFile,
    IdShowFolder,
    IdDelete,
    IdCloseButton,
};

struct DialogState {
    DialogContext context;
    tool_chrome::ThemeBrushes brushes;
    std::vector<TopperFileRow> rows;
    DialogResult result;
    HFONT titleFont = nullptr;
    HWND window = nullptr;
};

const TopperFileRow *selectedRow(const DialogState &state);
/* Rescans the table's topper files into the list, keeps the selection
 * where it can, refreshes the hint line and the buttons. */
void refreshList(DialogState &state);
void drawRow(const DialogState &state, const DRAWITEMSTRUCT *item);
void useSelected(DialogState &state);
/* Picks a video to install beside this table; the caller installs it. */
void addFile(DialogState &state);
void showInFolder(const DialogState &state);
void deleteSelected(DialogState &state);

}  // namespace detail
}  // namespace kiki::native::backglass::topper_manager
