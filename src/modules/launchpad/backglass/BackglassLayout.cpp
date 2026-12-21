#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "BackglassLayout.h"
#include "modules/download_accounts/AccountForm.h"
#include "modules/workspace/shell/DialogChrome.h"
#include "BackglassWindowDetail.h"
#include "TopperSource.h"
#include "platform/windows/dialogs/TextInputStyle.h"
#include "platform/windows/style/Style.h"
#include <algorithm>
namespace kiki::native::backglass {
using tool_chrome::scaled;

dpi_scaling::Bounds signInBounds(HWND window) {
    RECT client{};
    GetClientRect(window, &client);
    const UINT dpi = dpi_scaling::forWindow(window);
    const int width = dpi_scaling::logical(dpi, client.right);
    const int height = dpi_scaling::logical(dpi, client.bottom);
    const int w = std::min(600, width - 2 * dialog_chrome::inset);
    constexpr int h = 268;
    const int available = height - dialog_chrome::headerHeight - dialog_chrome::footer;
    return {(width - w)/2, dialog_chrome::headerHeight + std::max(0, (available - h)/2), w, h};
}

void layoutMediaWindow(HWND window, MediaKind kind, bool signInVisible, bool sharedAccess) {
    if (!window) return;
    RECT client{};
    GetClientRect(window, &client);
    const auto px = [window](int n) { return scaled(window, n); };
    const bool compact = client.bottom < px(560);
    const int margin = px(dialog_chrome::inset);
    const int gap = px(compact ? 6 : 8);
    const int buttonHeight = px(dialog_chrome::actionHeight);
    const int lineHeight = px(20);
    const int fieldHeight = px(38);
    dialog_chrome::layoutCaption(window, {IdPin, IdClose});
    const int contentWidth = std::max<LONG>(1, client.right - 2 * margin);
    const int footerTop = client.bottom - px(dialog_chrome::footer);
    const int messageTop = footerTop + (buttonHeight - lineHeight) / 2;
    const int closeWidth = px(88);
    const int footerRight = client.right - margin - closeWidth - gap;
    MoveWindow(GetDlgItem(window, IdCloseButton), client.right - margin - closeWidth,
               footerTop, closeWidth, buttonHeight, TRUE);
    const int signOutWidth = px(84);
    MoveWindow(GetDlgItem(window, IdSignOut), footerRight - signOutWidth,
               messageTop - px(5), signOutWidth, lineHeight + px(10), TRUE);
    const int accountWidth = std::min(contentWidth / 3, px(286));
    MoveWindow(GetDlgItem(window, IdAccount), footerRight - signOutWidth - gap - accountWidth,
               messageTop, accountWidth, lineHeight, TRUE);
    MoveWindow(GetDlgItem(window, IdMessage), margin, messageTop,
               std::max(1, contentWidth - closeWidth - signOutWidth - accountWidth - 3 * gap),
               lineHeight, TRUE);

    if (signInVisible) {
        const auto panel = signInBounds(window);
        const auto dpi = dpi_scaling::forWindow(window);
        const int left = panel.x + dialog_chrome::inset;
        const int width = panel.width - 2 * dialog_chrome::inset;
        const int right = left + width;
        const int actions = panel.y + panel.height - dialog_chrome::footer;
        dpi_scaling::place(GetDlgItem(window, IdSignInTitle), dpi, {left, panel.y + 12, width, 36}, true);
        account_form::layout(window, {IdNameLabel, IdName, IdPasswordLabel, IdPassword, IdSignInNote},
                             left, panel.y + 56, width);
        dpi_scaling::place(GetDlgItem(window, IdSignInCancel), dpi,
                           {right - 236, actions, 104, dialog_chrome::actionHeight}, true);
        dpi_scaling::place(GetDlgItem(window, IdSignIn), dpi,
                           {right - 120, actions, 120, dialog_chrome::actionHeight}, true);
        return;
    }
    int top = px(dialog_chrome::headerHeight + (compact ? 2 : 8));
    HWND guide = GetDlgItem(window, IdTopperGuide);
    if (guide && (GetWindowLongPtrW(guide, GWL_STYLE) & WS_VISIBLE)) {
        wchar_t text[1024]{};
        GetWindowTextW(guide, text, 1024);
        const HDC dc = GetDC(guide);
        const auto font = SelectObject(dc, reinterpret_cast<HFONT>(SendMessageW(guide, WM_GETFONT, 0, 0)));
        RECT measured{0, 0, contentWidth, 0};
        DrawTextW(dc, text, -1, &measured, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
        SelectObject(dc, font);
        ReleaseDC(guide, dc);
        const int guideHeight = std::max(lineHeight, static_cast<int>(measured.bottom));
        MoveWindow(guide, margin, top, contentWidth, guideHeight, TRUE);
        top += guideHeight + gap;
    }
    /* The Kiki filter rides the search row: both decide what the list
     * shows, rather than acting on a selection the way the buttons along
     * the bottom do. Both media kinds have a Kiki library; ROM mode has
     * none, so its search box takes the whole row. */
    const bool kikiLibrary = sharedAccess && hasKikiMediaLibrary(kind);
    const bool showAll = kikiLibrary && kind != MediaKind::Topper;
    const int showAllWidth = showAll ? scaled(window, 190) : 0;
    const int retryWidth = kikiLibrary ? scaled(window, 166) : 0;
    const int searchWidth = std::max(
        1, contentWidth - showAllWidth - retryWidth - (kikiLibrary ? gap : 0) -
               (showAll ? gap : 0));
    text_input_style::place(
        GetDlgItem(window, IdSearch), margin, top, searchWidth, fieldHeight);
    if (kikiLibrary) {
        MoveWindow(GetDlgItem(window, IdShowAllTranslites),
                   margin + searchWidth + gap, top, showAllWidth, fieldHeight, TRUE);
        MoveWindow(GetDlgItem(window, IdRetryTranslites),
                   client.right - margin - retryWidth, top, retryWidth, fieldHeight, TRUE);
    }
    top += fieldHeight + gap;
    /* The status line, with the Explorer link at its right end. */
    const int showFileWidth = scaled(window, 92);
    MoveWindow(GetDlgItem(window, IdInstalledStatus), margin, top,
               std::max(1, contentWidth - showFileWidth - gap), lineHeight,
               TRUE);
    MoveWindow(GetDlgItem(window, IdShowFile),
               client.right - margin - showFileWidth, top - scaled(window, 3),
               showFileWidth, lineHeight + scaled(window, 6), TRUE);
    top += lineHeight + gap / 2;
    /* The catalog note names the spreadsheet; the link to it sits at the
     * note's right end. */
    const int refreshWidth = scaled(window, 164);
    const int linkWidth = scaled(window, 150);
    MoveWindow(GetDlgItem(window, IdRefreshSpreadsheet),
               client.right - margin - refreshWidth - gap - linkWidth,
               top - scaled(window, 3), refreshWidth, lineHeight + scaled(window, 6), TRUE);
    MoveWindow(GetDlgItem(window, IdOpenSpreadsheet),
               client.right - margin - linkWidth, top - scaled(window, 3),
               linkWidth, lineHeight + scaled(window, 6), TRUE);
    MoveWindow(GetDlgItem(window, IdCatalogNote), margin, top,
               std::max(1, contentWidth - linkWidth - refreshWidth - 2 * gap), lineHeight, TRUE);
    top += lineHeight + gap;

    // Keep the selected release's action at the right. Scale the secondary
    // controls together so Topper source never wraps to an isolated row.
    struct Action { int id; int width; };
    const Action actions[] = {{IdRemove, 146}, {IdTopperSettings, 142},
        {IdInstallFile, kind == MediaKind::Topper ? 150 : 200}, {IdOpenPage, 194}};
    const auto visible = [window](int id) {
        return (GetWindowLongPtrW(GetDlgItem(window, id), GWL_STYLE) & WS_VISIBLE) != 0;
    };
    int desired = 0, count = 0;
    for (const auto &action : actions) {
        if (!visible(action.id)) continue;
        desired += action.width;
        ++count;
    }
    const int primary = px(174);
    const int actionsTop = footerTop - buttonHeight - px(12);
    const int available = std::min(px(desired), contentWidth - primary - count*gap);
    int offset = 0, index = 0;
    for (const auto &action : actions) {
        if (!visible(action.id)) continue;
        const int x = margin + MulDiv(offset, available, desired) + index*gap;
        const int width = MulDiv(offset + action.width, available, desired) - MulDiv(offset, available, desired);
        MoveWindow(GetDlgItem(window, action.id), x, actionsTop, width, buttonHeight, TRUE);
        offset += action.width;
        ++index;
    }
    MoveWindow(GetDlgItem(window, IdDownload), client.right - margin - primary, actionsTop,
               primary, buttonHeight, TRUE);
    int listBottom = actionsTop - gap;
    if (visible(IdFeedbackAll)) {
        const int h = px(34), y = listBottom - h;
        const int history = client.right - margin - px(115);
        const int left = margin + px(160) + gap;
        const bool tabs = (GetWindowLongPtrW(GetDlgItem(window, IdFeedbackRate), GWL_STYLE) & WS_VISIBLE) != 0;
        const int comment = tabs ? left + px(70) + gap : left;
        const int choice = left + px(180) + gap;
        MoveWindow(GetDlgItem(window, IdFeedbackOpen), margin, y, px(160), h, TRUE);
        MoveWindow(GetDlgItem(window, IdFeedbackRate), left, y, px(70), h, TRUE);
        MoveWindow(GetDlgItem(window, IdFeedbackComment), comment, y, choice-gap-comment, h, TRUE);
        MoveWindow(GetDlgItem(window, IdFeedbackChoice), choice, y, std::max(1, history-gap-choice), h, TRUE);
        MoveWindow(GetDlgItem(window, IdFeedbackAll), history, y, px(115), h, TRUE);
        listBottom = y - gap;
    }
    MoveWindow(GetDlgItem(window, IdOptions), margin, top, contentWidth,
               std::max(1, listBottom - top), TRUE);
    tool_chrome::roundChildWindow(GetDlgItem(window, IdOptions), 2 * ui_style::surface_style::actionCorner);
}

} // namespace kiki::native::backglass
