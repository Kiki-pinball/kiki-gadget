#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "modules/workspace/shell/PickerCard.h"
#include "platform/windows/WindowRedrawBatch.h"
#include "modules/workspace/shell/DownloadBrowser.h"
#include "DriveTablesWindowDetail.h"
#include "modules/download_accounts/GoogleDriveFiles.h"
#include "platform/windows/style/Style.h"

#include "modules/workspace/shell/ThemedListBox.h"

#include <algorithm>
#include <cwctype>
#include <filesystem>

namespace kiki::native::drive_tables {
namespace {

using tool_chrome::scaled;

HWND add(const State &state, const wchar_t *className, const wchar_t *text,
         DWORD style, int id) {
    return tool_chrome::addChild(state.window, state.instance, className,
                                 text, style, id);
}

HFONT derivedFont(HWND control, int weight, int heightDelta) {
    HFONT base = reinterpret_cast<HFONT>(SendMessageW(control, WM_GETFONT, 0, 0));
    LOGFONTW description{};
    if (!base || !GetObjectW(base, sizeof(description), &description))
        return nullptr;
    description.lfWeight = weight;
    if (heightDelta) {
        const int sign = description.lfHeight < 0 ? -1 : 1;
        description.lfHeight += sign * heightDelta;
    }
    return CreateFontIndirectW(&description);
}

void drawClipped(HDC device, const std::wstring &text, RECT bounds,
                 UINT format) {
    if (text.empty()) return;
    DrawTextW(device, text.c_str(), static_cast<int>(text.size()), &bounds,
              format | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
}

constexpr int filterTop = dialog_chrome::headerHeight + ui_style::space::medium;

download_browser::Layout bandsFor(HWND window) {
    return {window, scaled(window, filterTop + 76), kProgressBarHeight, false};
}

std::wstring comparablePath(std::wstring path) {
    for (wchar_t &character : path) {
        if (character == L'/') character = L'\\';
        character = static_cast<wchar_t>(std::towlower(character));
    }
    return path;
}

std::uint64_t partialSize(const std::wstring &destination) {
    std::error_code ignored;
    const auto bytes = std::filesystem::file_size(
        std::filesystem::path(destination + L".part"), ignored);
    return ignored ? 0 : bytes;
}

}  // namespace

void State::createControls() {
    add(*this, L"BUTTON", L"Pin window", BS_PUSHBUTTON, IdPin);
    add(*this, L"BUTTON", L"Close window", BS_PUSHBUTTON, IdClose);
    add(*this, L"STATIC", L"", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS | SS_CENTERIMAGE,
        IdGameLabel);
    HWND folder = add(*this, L"COMBOBOX", L"",
                      CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, IdFolder);
    tool_chrome::applyComboTheme(folder, brushes.theme());
    add(*this, L"STATIC", L"", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS,
        IdFolderNote);
    HWND list = add(*this, L"LISTBOX", L"",
                    LBS_NOTIFY | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS |
                        LBS_NOINTEGRALHEIGHT | WS_TABSTOP,
                    IdList);
    SendMessageW(list, LB_SETITEMHEIGHT, 0, scaled(window, kRowHeight));
    themed_list_box::apply(list, brushes.theme());
    add(*this, L"STATIC", L"", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, IdStatus);
    add(*this, L"STATIC", L"", SS_LEFT | SS_NOPREFIX, IdNotice);
    add(*this, L"BUTTON", L"Try again", BS_PUSHBUTTON | WS_TABSTOP, IdRetry);
    ShowWindow(GetDlgItem(window, IdRetry), SW_HIDE);
    add(*this, L"BUTTON", L"Download and use this table",
        BS_DEFPUSHBUTTON | WS_TABSTOP, IdPrimary);
    add(*this, L"BUTTON", L"Open in browser", BS_PUSHBUTTON | WS_TABSTOP,
        IdOpenBrowser);
    add(*this, L"BUTTON", L"Close", BS_PUSHBUTTON | WS_TABSTOP, IdCloseButton);
    dialog_chrome::watchButtons(window);
}

void State::createFonts() {
    HFONT previousTitle = titleFont;
    HFONT previousSmall = smallFont;
    HWND list = GetDlgItem(window, IdList);
    titleFont = derivedFont(list, FW_SEMIBOLD, 2);
    smallFont = derivedFont(list, FW_NORMAL, -1);
    if (previousTitle) DeleteObject(previousTitle);
    if (previousSmall) DeleteObject(previousSmall);
}

void State::layout() const {
    if (!window) return;
    const auto b = bandsFor(window);
    const auto px = [this](int n) { return scaled(window, n); };
    const int margin = b.margin, gap = b.gap, contentWidth = b.width;
    const int right = margin + contentWidth, lineHeight = b.lineHeight;
    const int top = px(filterTop);
    dialog_chrome::layoutCaption(window, {IdPin, IdClose});
    const int labelWidth = std::min(contentWidth / 3, px(292));
    MoveWindow(GetDlgItem(window, IdGameLabel), margin, top, labelWidth, px(38), TRUE);
    MoveWindow(GetDlgItem(window, IdFolder), margin + labelWidth + gap, top,
               std::max(1, contentWidth - labelWidth - gap), px(320), TRUE);
    MoveWindow(GetDlgItem(window, IdFolderNote), margin, top + px(46), contentWidth, lineHeight, TRUE);
    b.placeList(window, IdList);
    MoveWindow(GetDlgItem(window, IdStatus), margin, b.statusTop,
               contentWidth, lineHeight, TRUE);
    /* The retry button shares the notice band; the notice keeps the width
     * beside it whether or not the button is shown. */
    const int retryWidth = scaled(window, 110);
    MoveWindow(GetDlgItem(window, IdRetry), right - retryWidth,
               b.noticeTop, retryWidth, lineHeight * 2, TRUE);
    MoveWindow(GetDlgItem(window, IdNotice), margin, b.noticeTop,
               std::max(1, contentWidth - retryWidth - gap), lineHeight * 2,
               TRUE);

    MoveWindow(GetDlgItem(window, IdOpenBrowser), margin, b.actionsTop, px(170), px(dialog_chrome::actionHeight), TRUE);
    dialog_chrome::layoutActions(window, {{IdCloseButton, 96}, {IdPrimary, 248}});
}

RECT State::progressBarRect() const {
    return bandsFor(window).track;
}

void State::applyTheme() {
    if (!window || !brushes.updateDialog(context.launchpadPalette)) return;
    tool_chrome::applyFrame(window, brushes.theme());
    themed_list_box::apply(GetDlgItem(window, IdList), brushes.theme());
    tool_chrome::applyComboTheme(GetDlgItem(window, IdFolder), brushes.theme());
    RedrawWindow(window, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW | RDW_NOERASE);
}

void State::togglePinned() {
    if (!window) return;
    pinPreferenceExplicit = true;
    tool_chrome::setPinned(window, !tool_chrome::pinned(window));
    InvalidateRect(GetDlgItem(window, IdPin), nullptr, FALSE);
    savePlacement();
}

void State::savePlacement() const {
    if (window && context.paths)
        tool_placement::save(window, *context.paths, kPlacementScope,
                             kPlacementKey, pinPreferenceExplicit);
}

void State::setNotice(const std::wstring &text, bool warning) {
    if (!window) return;
    HWND control = GetDlgItem(window, IdNotice);
    const bool colorChanged = noticeWarning != warning;
    noticeWarning = warning;
    if (tool_chrome::setTextIfChanged(control, text.c_str()) || colorChanged)
        InvalidateRect(control, nullptr, TRUE);
}

void State::setStatus(const std::wstring &text) const {
    if (window)
        tool_chrome::setTextIfChanged(GetDlgItem(window, IdStatus), text.c_str());
}

void State::refreshGameLabel() const {
    const std::wstring text =
        L"Folder for " + (context.gameDisplayName.empty()
                              ? std::wstring(L"the selected game")
                              : context.gameDisplayName);
    tool_chrome::setTextIfChanged(GetDlgItem(window, IdGameLabel), text.c_str());
}

void State::refreshFolderNote() const {
    std::wstring note;
    if (rootLoading)
        note = L"Reading Kiki's Google Drive...";
    else if (!rootLoaded)
        note = L"Kiki's Google Drive has not been read.";
    else if (folders.empty())
        note = L"No table folders are shared with your Google account. Retry after access is granted.";
    else if (selectedFolder < 0)
        note = std::to_wstring(folders.size()) +
               L" game folders shared with your Google account. Choose one above.";
    else if (folderChosenByUser)
        note = L"Folder chosen by you; the listing is read live from Kiki's Google Drive.";
    else
        note = L"Matched to the game automatically; pick another folder if it is wrong.";
    tool_chrome::setTextIfChanged(GetDlgItem(window, IdFolderNote), note.c_str());
}

void State::refreshDestination() const {
    if (downloading) return;
    setStatus(context.tableDirectory.empty()
                  ? std::wstring(L"This game has no folder to save a table into.")
                  : L"Saves to " + displayPath(context.tableDirectory));
}

void State::fillFolders() {
    HWND combo = GetDlgItem(window, IdFolder);
    const WindowRedrawBatch batch(combo);
    SendMessageW(combo, CB_RESETCONTENT, 0, 0);
    for (const DriveEntry &folder : folders)
        SendMessageW(combo, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(folder.name.c_str()));
    SendMessageW(combo, CB_SETCURSEL,
                 static_cast<WPARAM>(selectedFolder < 0 ? -1 : selectedFolder), 0);
    EnableWindow(combo, !folders.empty() && !downloading);
    refreshFolderNote();
}

std::wstring State::destinationFor(const DriveEntry &file) const {
    return joinPath(context.tableDirectory, google_drive::localFileName(file));
}

/* Re-measures what sits in the game folder for every row and refills the
 * list, keeping the selection by file ID so a finished download updates its
 * own row's availability without the user losing their place. */
void State::refreshRows() {
    const Row *previous = selectedRowInfo();
    const std::wstring keep = previous ? previous->offer.table.id : std::wstring();
    const std::wstring current = comparablePath(context.currentTableFile);
    for (Row &row : rows) {
        const std::wstring destination = destinationFor(row.offer.table);
        row.installed = !context.tableDirectory.empty() && regularFile(destination);
        row.current = row.installed && !current.empty() &&
                      comparablePath(destination) == current;
        row.partialBytes = row.installed ? 0 : partialSize(destination);
    }

    HWND list = GetDlgItem(window, IdList);
    {
        const WindowRedrawBatch batch(list);
        SendMessageW(list, LB_RESETCONTENT, 0, 0);
        if (rows.empty()) {
            if (!placeholder.empty())
                SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(placeholder.c_str()));
        } else {
            for (const Row &row : rows)
                SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(row.offer.table.name.c_str()));
            if (!keep.empty()) selectRowById(keep);
            if (selectedRow() < 0) SendMessageW(list, LB_SETCURSEL, 0, 0);
        }
    }
    refreshActions();
}

PrimaryButton State::primaryButton() const {
    PrimaryButton primary;
    if (downloading) {
        primary.action = PrimaryAction::Cancel;
        primary.label = L"Cancel download";
        primary.enabled = !downloadCancel || !downloadCancel->load();
        return primary;
    }
    const Row *row = selectedRowInfo();
    if (!row) {
        primary.label = L"Download and use this table";
        return primary;
    }
    if (row->installed) {
        primary.action = row->current ? PrimaryAction::Continue : PrimaryAction::UseInstalled;
        primary.label = row->current ? L"Continue in Gadget" : L"Use this table";
        primary.enabled = !row->current || static_cast<bool>(context.onContinue);
        return primary;
    }
    primary.action = row->partialBytes ? PrimaryAction::Resume
                                       : PrimaryAction::Download;
    primary.label = row->partialBytes ? L"Resume download"
                                      : L"Download and use this table";
    primary.enabled = !context.tableDirectory.empty();
    return primary;
}

void State::refreshSelectionPanel() const {
    bandsFor(window).invalidateSelection(window);
}

void State::refreshActions() const {
    refreshSelectionPanel();
    const PrimaryButton primary = primaryButton();
    HWND primaryButtonWindow = GetDlgItem(window, IdPrimary);
    if (tool_chrome::setTextIfChanged(primaryButtonWindow, primary.label.c_str()))
        InvalidateRect(primaryButtonWindow, nullptr, FALSE);
    EnableWindow(primaryButtonWindow, primary.enabled);
    /* The list stays visible during a transfer so the row and its badges
     * remain in view, but nothing else can be picked until it ends. */
    EnableWindow(GetDlgItem(window, IdList), !downloading);
    EnableWindow(GetDlgItem(window, IdFolder), !downloading && !folders.empty());
    EnableWindow(GetDlgItem(window, IdRetry), !downloading);
}

int State::selectedRow() const {
    if (rows.empty()) return -1;
    const LRESULT index = SendMessageW(GetDlgItem(window, IdList),
                                       LB_GETCURSEL, 0, 0);
    if (index == LB_ERR || index < 0 ||
        static_cast<std::size_t>(index) >= rows.size())
        return -1;
    return static_cast<int>(index);
}

const Row *State::selectedRowInfo() const {
    const int row = selectedRow();
    return row < 0 ? nullptr : &rows[static_cast<std::size_t>(row)];
}

void State::selectRowById(const std::wstring &tableFileId) {
    for (std::size_t index = 0; index < rows.size(); ++index) {
        if (rows[index].offer.table.id != tableFileId) continue;
        SendMessageW(GetDlgItem(window, IdList), LB_SETCURSEL,
                     static_cast<WPARAM>(index), 0);
        return;
    }
}

void State::drawRow(const DRAWITEMSTRUCT *item) {
    if (!item) return;
    const tool_theme::Theme &theme = brushes.theme();
    HWND list = item->hwndItem;
    picker_card::background(*item, theme);
    if (item->itemID == static_cast<UINT>(-1)) return;
    SetBkMode(item->hDC, TRANSPARENT);

    if (rows.empty()) {
        /* The single placeholder row: a centered message, never selected. */
        SetTextColor(item->hDC, theme.muted);
        drawClipped(item->hDC, placeholder, item->rcItem, DT_CENTER | DT_VCENTER);
        return;
    }
    if (item->itemID >= rows.size()) return;
    const Row &row = rows[item->itemID];

    const RECT card = picker_card::draw(*item, theme);

    /* Badges stack from the right edge, vertically centered; the text
     * lines get what is left of the width. */
    const int textLeft = card.left + scaled(list, ui_style::form::rowPadding);
    int textRight = card.right - scaled(list, ui_style::form::rowPadding);
    {
        struct Badge { std::wstring label; bool accent; };
        std::vector<Badge> badges;
        if (row.current) badges.push_back({L"Current", true});
        else if (row.installed) badges.push_back({L"Installed", true});
        else if (row.partialBytes)
            badges.push_back({L"Partial " + sizeText(row.partialBytes), false});
        else badges.push_back({L"VPX", false});
        HGDIOBJ previous = smallFont ? SelectObject(item->hDC, smallFont) : nullptr;
        const int badgeHeight = scaled(list, 22);
        const int badgeTop = (card.top + card.bottom - badgeHeight) / 2;
        int badgeRight = textRight;
        for (const Badge &badge : badges) {
            SIZE size{};
            GetTextExtentPoint32W(item->hDC, badge.label.c_str(),
                                  static_cast<int>(badge.label.size()), &size);
            const int badgeWidth = size.cx + scaled(list, 18);
            if (badgeRight - badgeWidth < textLeft + scaled(list, 120)) break;
            const RECT pill{badgeRight - badgeWidth, badgeTop, badgeRight,
                            badgeTop + badgeHeight};
            ui_style::fillSurface(item->hDC, pill, theme.well,
                        badge.accent ? theme.accent : theme.edge, badgeHeight);
            SetTextColor(item->hDC, badge.accent ? theme.accent : theme.text);
            drawClipped(item->hDC, badge.label, pill, DT_CENTER | DT_VCENTER);
            badgeRight -= badgeWidth + scaled(list, 6);
        }
        textRight = badgeRight - scaled(list, 8);
        if (previous) SelectObject(item->hDC, previous);
    }

    // A paint pass can cover many rows. Let the message loop start lookups
    // after painting, using the current folder and scroll position.
    const std::wstring &fileId = row.offer.table.id;
    std::wstring detail = companionSummary(row.offer);
    const auto size = knownSizes.find(fileId);
    if (size != knownSizes.end()) {
        detail += L"  Ãƒâ€šÃ‚Â·  " + sizeText(size->second);
    } else if (sizesFailed.count(fileId)) {
        detail += L"  Ãƒâ€šÃ‚Â·  size unavailable";
    } else if (!fileId.empty() && !sizeQueryPosted && sizesRequested.size() < kMaxSizeQueries &&
               !sizesRequested.count(fileId)) {
        sizeQueryPosted = PostMessageW(window, kQueryVisibleSizes, 0, 0) != FALSE;
    }

    const int lineHeight = scaled(list, 24);
    const int lineTop = (card.top + card.bottom) / 2 - lineHeight;
    {
        HGDIOBJ previous = titleFont ? SelectObject(item->hDC, titleFont) : nullptr;
        SetTextColor(item->hDC, theme.text);
        drawClipped(item->hDC, row.offer.table.name,
                    RECT{textLeft, lineTop, textRight, lineTop + lineHeight},
                    DT_LEFT | DT_VCENTER);
        if (previous) SelectObject(item->hDC, previous);
    }
    {
        HGDIOBJ previous = smallFont ? SelectObject(item->hDC, smallFont) : nullptr;
        SetTextColor(item->hDC, theme.muted);
        drawClipped(item->hDC, detail,
                    RECT{textLeft, lineTop + lineHeight, textRight,
                         lineTop + 2 * lineHeight},
                    DT_LEFT | DT_VCENTER);
        if (previous) SelectObject(item->hDC, previous);
    }
}

void State::paintBrowser(HDC device, const RECT &client) const {
    const auto &theme = brushes.theme();
    const auto b = bandsFor(window);
    b.frame(window, device, client, theme, IdList, kWindowTitle,
            context.gameDisplayName.empty() ? L"Choose a folder and a table for this game." :
            L"Choose a folder and a table for " + context.gameDisplayName + L".");
    if (!IsRectEmpty(&b.selection)) {
        const auto *row = selectedRowInfo();
        const auto size = row ? knownSizes.find(row->offer.table.id) : knownSizes.end();
        const auto folder = selectedFolder >= 0 && static_cast<std::size_t>(selectedFolder) < folders.size()
            ? folders[selectedFolder].name : L"\u2014";
        download_browser::paintSelection(window, device, b.selection, theme, titleFont,
            L"Selected table", row ? row->offer.table.name : L"Select a table to see its details.",
            {{{L"Folder", folder},
              {L"Download", size != knownSizes.end() ? sizeText(size->second) : L"\u2014"},
              {L"Includes", row ? companionSummary(row->offer) : L"\u2014"}}}, ui_style::setup::Mark::Folder);
    }
    if (downloading)
        ui_style::form::downloadProgress(device, window, b.track, theme, downloadedBytes, downloadTotal);
}

}  // namespace kiki::native::drive_tables
