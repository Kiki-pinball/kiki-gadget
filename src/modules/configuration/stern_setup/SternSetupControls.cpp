#include "SternSetupWindowDetail.h"

#include "platform/windows/WindowRedrawBatch.h"
#include "platform/windows/dialogs/OwnedDialog.h"
#include "platform/windows/style/FormSurface.h"

#include <commctrl.h>

namespace kiki::native::stern::detail {

void applyFieldFont(HWND window, Context &context) {
    const auto font = ui_style::createPixelFont(-tool_chrome::scaled(window, ui_style::font::detailPixels));
    if (!font) return;
    for (int id : {kReleaseCombo, kFolderName, kDetected, kDestinationPreview, kReviewTable}) {
        if (const auto child = GetDlgItem(window, id))
            SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    }
    if (context.fieldFont) DeleteObject(context.fieldFont);
    context.fieldFont = font;
}

void layoutControls(HWND window, const Context &context) {
    RECT client{};
    GetClientRect(window, &client);
    const UINT dpi = dpi_scaling::forWindow(window);
    const int width = dpi_scaling::logical(dpi, client.right);
    const int height = dpi_scaling::logical(dpi, client.bottom);
    owned_dialog::roundCorners(window, client.right, client.bottom,
        dpi_scaling::pixels(dpi, ui_style::window::dialogCorner), &context.colors.line);

    constexpr int margin = ui_style::surface_style::margin;
    constexpr int browseWidth = 108;
    const int content = width - 2 * margin;
    const auto place = [&](int id, int x, int y, int w, int h) {
        dpi_scaling::place(GetDlgItem(window, id), dpi, {x, y, w, h});
    };
    const auto path = [&](int label, int edit, int top, int row) {
        const int right = width - margin - ui_style::card::padding;
        const int y = top + (row - kRowHeight) / 2;
        place(label, kPathInset, y + 10, right - kPathInset, 20);
        place(edit, kPathInset - ui_style::field::paddingX, y + 30,
              width - margin - kPathInset, top + row - y - 32);
    };
    if (context.review) {
        path(kReviewTableLabel, kReviewTable, kBodyTop, kReviewRowHeight);
        path(kPreviewLabel, kDestinationPreview, kBodyTop + kReviewRowHeight, kReviewRowHeight);
        place(kReviewNote, margin + 30, 336, content - 30, 22);
        place(kReviewChoice, margin + 30, 358, content - 30, 22);
    } else {
        const bool destination = context.offerDestination;
        const bool browse = destination && context.chooseTableDirectory;
        const int start = destination ? 98 : 186;
        if (destination) {
            place(kHint, margin + 200, start, content - 200, 22);
            path(kPreviewLabel, kDestinationPreview, kPreviewTop, 90);
            place(kReviewNote, margin, kPreviewTop + 94, content, 22);
        } else {
            path(kDetectedLabel, kDetected, kBodyTop, kRowHeight);
            place(kHint, margin, 352, content, 22);
        }
        place(kGameLabel, margin, start, destination ? 200 : content, 22);
        // A native combo's height includes its drop-down list.
        place(kReleaseCombo, margin, start + 28, content, 320);
        // Resizing an editable combo selects its whole value again, including
        // the initial WM_SIZE after WM_CREATE. Leave active searches alone.
        const auto combo = GetDlgItem(window, kReleaseCombo);
        if (GetFocus() != combo && !IsChild(combo, GetFocus()))
            SendMessageW(combo, CB_SETEDITSEL, 0, MAKELPARAM(0, 0));
        place(kFolderLabel, margin, start + 86, content, 22);
        place(kFolderName, margin, start + 114,
              browse ? content - browseWidth - ui_style::space::large : content, 40);
        if (browse)
            place(kChangeLocation, width - margin - browseWidth, start + 114, browseWidth, 40);
    }
    constexpr int action = ui_style::surface_style::actionHeight;
    const int primary = context.offerDestination ? 172 : 150;
    const int x = width - margin - primary;
    const int y = height - margin - action;
    if (context.review) place(kPathFormat, margin, y, 152, action);
    place(IDCANCEL, x - ui_style::space::large - 104, y, 104, action);
    place(IDOK, x, y, primary, action);
    InvalidateRect(window, nullptr, FALSE);
}

void showSetupPage(HWND window, Context &context) {
    const bool review = context.review.has_value();
    {
        const WindowRedrawBatch batch(window);
        const auto show = [&](int id, bool visible) {
            if (const auto control = GetDlgItem(window, id))
                ShowWindow(control, visible ? SW_SHOWNA : SW_HIDE);
        };
        for (int id : {kGameLabel, kReleaseCombo, kFolderLabel, kFolderName, kChangeLocation})
            show(id, !review);
        for (int id : {kReviewTableLabel, kReviewTable, kReviewChoice})
            show(id, review);
        show(kReviewNote, true);
        if (!review) show(kPathFormat, false);
        show(kHint, !review);
        SetWindowTextW(window, context.title());
        SetWindowTextW(GetDlgItem(window, IDCANCEL), review ? L"Back" : L"Cancel");
        SetWindowTextW(GetDlgItem(window, IDOK), context.nativeConfirmation && !review ? L"Review location" :
                       (context.romSet ? L"Install ROM set" : L"Install game files"));
        updateDestinationPreview(window, &context);
        layoutControls(window, context);
    }
    if (IsWindowVisible(window))
        SetFocus(GetDlgItem(window, review ? IDOK : kFolderName));
}

bool initializeControls(HWND window, Context *context) {
    tool_chrome::applyFrame(window, context->brushes.theme());
    const auto add = [&](int id, const wchar_t *kind, const wchar_t *text, DWORD style) {
        return tool_chrome::addChild(window, GetModuleHandleW(nullptr), kind, text, style, id);
    };
    const auto label = [&](int id, const wchar_t *text) {
        return add(id, L"STATIC", text, SS_OWNERDRAW | SS_NOPREFIX);
    };
    const auto path = [&](int title, const wchar_t *text, int edit, const wchar_t *value = L"") {
        return label(title, text) && add(edit, L"EDIT", value,
            WS_TABSTOP | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL);
    };
    const bool destination = context->offerDestination;
    if (!destination && !path(kDetectedLabel, L"Name detected in the ROM", kDetected,
                              context->detectedName.c_str())) return false;
    if (!label(kGameLabel, destination ? L"Game (optional)" : L"Game and edition"))
        return false;
    HWND combo = add(kReleaseCombo, WC_COMBOBOXW, L"",
                     WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWN | CBS_AUTOHSCROLL);
    if (!combo) return false;
    SendMessageW(combo, CB_SETMINVISIBLE, 12, 0);
    COMBOBOXINFO info{};
    info.cbSize = sizeof(info);
    if (GetComboBoxInfo(combo, &info) && info.hwndItem)
        SendMessageW(info.hwndItem, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"Search games and editions"));
    LRESULT initialIndex = CB_ERR;
    for (const auto &choice : context->choices) {
        const std::wstring name = displayName(*choice.release);
        const auto index = SendMessageW(combo, CB_ADDSTRING, 0,
                                        reinterpret_cast<LPARAM>(name.c_str()));
        if (index < 0) return false;
        if (choice.release == context->initialSelection) initialIndex = index;
    }
    SendMessageW(combo, CB_SETCURSEL, initialIndex, 0);

    if (!label(kFolderLabel, destination ? L"Table folder" : L"New folder name")) return false;
    HWND folder = add(kFolderName, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL);
    if (!folder) return false;
    SendMessageW(folder, EM_SETLIMITTEXT, 32767, 0);
    if (destination) {
        SendMessageW(folder, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"Enter the full folder path"));
        if (context->chooseTableDirectory &&
            !add(kChangeLocation, L"BUTTON", L"Browse\u2026", WS_TABSTOP)) return false;
        if (!label(kHint, L"Suggests a folder name only") ||
            !path(kReviewTableLabel, L"", kReviewTable) ||
            !path(kPreviewLabel, L"", kDestinationPreview) ||
            !label(kReviewNote, L"Existing tables, scripts, settings and ROM versions stay in place.") ||
            !label(kReviewChoice, L"Kiki checks the ROM before selecting it for this table.") ||
            !add(kPathFormat, L"BUTTON", L"Show full paths", WS_TABSTOP))
            return false;
    } else if (!label(kHint, L"Your source files and runtime profile stay unchanged.")) {
        return false;
    }
    if (!add(IDCANCEL, L"BUTTON", L"Cancel", WS_TABSTOP) ||
        !add(IDOK, L"BUTTON", L"Use this name", WS_TABSTOP)) return false;
    for (int id : {kChangeLocation, kPathFormat, IDCANCEL, IDOK})
        owner_draw_button::apply(GetDlgItem(window, id), true);

    applyFieldFont(window, *context);
    updateSelectedReleaseAndGeneratedFolderName(window, context);
    if (destination) showSetupPage(window, *context);
    else layoutControls(window, *context);
    return true;
}

}  // namespace kiki::native::stern::detail
