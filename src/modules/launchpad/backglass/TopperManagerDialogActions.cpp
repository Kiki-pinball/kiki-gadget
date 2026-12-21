#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "platform/windows/style/FormSurface.h"
#include "TopperManagerDialogDetail.h"
#include "platform/windows/WindowRedrawBatch.h"
#include "modules/workspace/shell/ThemedListBox.h"

#include "TopperInstall.h"
#include "TopperMedia.h"
#include "TopperSource.h"
#include "platform/windows/dialogs/Notice.h"

#include <commdlg.h>
#include <shellapi.h>

#include <filesystem>

namespace kiki::native::backglass::topper_manager {
namespace detail {
namespace {

namespace fs = std::filesystem;

unsigned long long fileSize(const std::wstring &path) {
    std::error_code failure;
    const auto size = fs::file_size(fs::path(path), failure);
    return failure ? 0 : size;
}

}  // namespace

const TopperFileRow *selectedRow(const DialogState &state) {
    const LRESULT index = SendMessageW(GetDlgItem(state.window, IdList),
                                       LB_GETCURSEL, 0, 0);
    if (index == LB_ERR || index < 0 ||
        static_cast<std::size_t>(index) >= state.rows.size())
        return nullptr;
    return &state.rows[static_cast<std::size_t>(index)];
}

void refreshList(DialogState &state) {
    HWND list = GetDlgItem(state.window, IdList);
    const LRESULT previous = SendMessageW(list, LB_GETCURSEL, 0, 0);
    const WindowRedrawBatch redraw(list);
    SendMessageW(list, LB_RESETCONTENT, 0, 0);
    std::wstring video, image;
    topperInstalled(state.context.tablePath, &video);
    topperImageInstalled(state.context.tablePath, &image);
    state.rows = topperFileRows(video, video.empty() ? 0 : fileSize(video),
                                image, image.empty() ? 0 : fileSize(image),
                                state.context.kikiBuiltIn,
                                state.context.gameLabel,
                                state.context.activeKind, staticTopperImageInstalled(state.context.tablePath));
    for (const TopperFileRow &row : state.rows)
        SendMessageW(list, LB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(row.title.c_str()));
    if (!state.rows.empty())
        SendMessageW(list, LB_SETCURSEL,
                     previous >= 0 && static_cast<std::size_t>(previous) <
                             state.rows.size()
                         ? previous : 0, 0);
    const TopperFileRow *selected = selectedRow(state);
    const bool kikiBlocked = selected && selected->kiki &&
        !state.context.kikiBlocked.empty();
    const bool showingSelected = selected && selected->active;
    /* The selected row already being what shows is an answer, not a task:
     * say so instead of leaving a silently disabled button. */
    tool_chrome::setTextIfChanged(GetDlgItem(state.window, IdUse),
                                  showingSelected ? L"Showing now"
                                                  : L"Show this topper");
    tool_chrome::setTextIfChanged(
        GetDlgItem(state.window, IdNote),
        state.rows.empty()
            ? L"No toppers for this game yet. Download one from the list "
              L"behind this window, or install a video file."
        : kikiBlocked ? state.context.kikiBlocked.c_str()
        : showingSelected
            ? L"This topper is on — there's nothing else to set up."
            : topper_media::scopeDescription(state.context.tablePath).c_str());
    EnableWindow(GetDlgItem(state.window, IdUse),
                 selected && !selected->active && !kikiBlocked);
    EnableWindow(GetDlgItem(state.window, IdShowFolder),
                 selected && !selected->path.empty());
    EnableWindow(GetDlgItem(state.window, IdDelete),
                 selected && selected->deletable);
}

void drawRow(const DialogState &state, const DRAWITEMSTRUCT *item) {
    if (!item) return;
    const tool_theme::Theme &theme = state.brushes.theme();
    const bool selected = (item->itemState & ODS_SELECTED) != 0;
    HBRUSH background = CreateSolidBrush(theme.panel);
    FillRect(item->hDC, &item->rcItem, background);
    DeleteObject(background);
    if (item->itemID == static_cast<UINT>(-1) ||
        item->itemID >= state.rows.size())
        return;
    const TopperFileRow &row = state.rows[item->itemID];
    HWND list = item->hwndItem;
    RECT card = item->rcItem;
    card.right -= themed_list_box::contentInset(list);
    const int gap = tool_chrome::scaled(list, ui_style::form::rowInset);
    InflateRect(&card, -gap, -gap);
    ui_style::form::card(*item, card, theme, selected);
    const int inset = tool_chrome::scaled(list, ui_style::form::rowPadding);
    const int lineHeight = (item->rcItem.bottom - item->rcItem.top) / 2;
    SetBkMode(item->hDC, TRANSPARENT);
    RECT title{item->rcItem.left + inset, item->rcItem.top +
                   tool_chrome::scaled(list, 4),
               item->rcItem.right - inset - themed_list_box::contentInset(list), item->rcItem.top + lineHeight};
    /* The state the toggle reports, on the row that provides it. */
    if (row.active) {
        SetTextColor(item->hDC, tool_theme::addButton(false).edge);
        DrawTextW(item->hDC, L"Showing now", -1, &title,
                  DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        title.right -= tool_chrome::scaled(list, 110);
    }
    HGDIOBJ previousFont = state.titleFont
        ? SelectObject(item->hDC, state.titleFont) : nullptr;
    /* Kiki's own toppers stand out from downloads. */
    SetTextColor(item->hDC, row.kiki ? theme.accent : theme.text);
    DrawTextW(item->hDC, row.title.c_str(), -1, &title,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX |
                  DT_END_ELLIPSIS);
    if (previousFont) SelectObject(item->hDC, previousFont);
    RECT detail{item->rcItem.left + inset, title.bottom,
                item->rcItem.right - inset - themed_list_box::contentInset(list),
                item->rcItem.bottom - tool_chrome::scaled(list, 4)};
    SetTextColor(item->hDC, theme.muted);
    DrawTextW(item->hDC, row.detail.c_str(), -1, &detail,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX |
                  DT_END_ELLIPSIS);
}

void useSelected(DialogState &state) {
    const TopperFileRow *row = selectedRow(state);
    if (!row || row->active) return;
    if (row->kiki && !state.context.kikiBlocked.empty()) {
        notice::show(state.window, state.context.kikiBlocked.c_str(),
                     L"Kiki topper is not ready", MB_OK | MB_ICONINFORMATION);
        return;
    }
    state.result.action = row->kind == TopperFileRow::Kind::Video
        ? DialogResult::Action::UseVideo
        : row->kiki ? DialogResult::Action::UseKiki : DialogResult::Action::UseImage;
    DestroyWindow(state.window);
}

void addFile(DialogState &state) {
    std::wstring path(32768, L'\0');
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = state.window;
    dialog.lpstrFile = path.data();
    dialog.nMaxFile = static_cast<DWORD>(path.size());
    dialog.lpstrFilter = kTopperFileFilter;
    dialog.lpstrTitle = L"Select a topper video to install for this table";
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (!GetOpenFileNameW(&dialog)) return;
    state.result.action = DialogResult::Action::InstallFile;
    state.result.path = path.c_str();
    DestroyWindow(state.window);
}

void showInFolder(const DialogState &state) {
    const TopperFileRow *row = selectedRow(state);
    if (!row || row->path.empty()) return;
    const std::wstring arguments = L"/select,\"" + row->path + L"\"";
    ShellExecuteW(state.window, L"open", L"explorer.exe", arguments.c_str(),
                  nullptr, SW_SHOWNORMAL);
}

void deleteSelected(DialogState &state) {
    const TopperFileRow *row = selectedRow(state);
    if (!row || !row->deletable) return;
    const auto kind = row->kind == TopperFileRow::Kind::Video
        ? topper_media::Kind::Video : topper_media::Kind::Image;
    if (!removeTopperWithConfirmation(state.window, state.context.tablePath, kind, row->title))
        return;
    refreshList(state);
    InvalidateRect(GetDlgItem(state.window, IdList), nullptr, TRUE);
}

}  // namespace detail
}  // namespace kiki::native::backglass::topper_manager
