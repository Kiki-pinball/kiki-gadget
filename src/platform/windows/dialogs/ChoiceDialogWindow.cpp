#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "../style/Style.h"
#include "../style/Surface.h"
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>

#include "ChoiceDialogDetail.h"
#include "DialogText.h"
#include "OwnedDialog.h"
#include "DialogButton.h"
#include "TextInputStyle.h"
#include "../CheckBoxStyle.h"
#include "modules/workspace/shell/ThemedListBox.h"

#include <array>
#include <cwctype>

namespace ui_style = kiki::native::ui_style;

namespace kiki::native::choice::detail {

RECT monitorWorkArea(HWND window, const RECT *proposed) {
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    const auto monitor = proposed ? MonitorFromRect(proposed, MONITOR_DEFAULTTONEAREST)
                                  : MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
    if (GetMonitorInfoW(monitor, &info)) return info.rcWork;
    return {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
}

int visibleCount(const Context& context) {
    return static_cast<int>(std::count_if(context.items->begin(), context.items->end(),
        [&](const auto& item) { return !item.hideUnlessVerified || context.verified; }));
}
void measureGeometry(HWND window, Context &context, UINT dpi, const RECT &work) {
    context.content = dialog_text::forMultilineEdit(context.content);
    context.dpi = dpi;
    const int width = dpi_scaling::logical(dpi, work.right - work.left);
    const int height = dpi_scaling::logical(dpi, work.bottom - work.top);
    const bool review = !context.reviewSubtitle.empty();
    const auto preliminary = calculateGeometry(width, height,
        visibleCount(context), 45, context.verification != nullptr, review);
    HDC dc = GetDC(window);
    HFONT font = createScaledFont(dpi, ui_style::font::controlPoints, FW_NORMAL);
    const auto oldFont = SelectObject(dc, font);
    RECT measured{0, 0, pixels(dpi, std::max(1, preliminary.width - 68 -
        2 * ui_style::field::paddingX - ui_style::scroll::width)), 0};
    DrawTextW(dc, context.content.c_str(), -1, &measured, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(dc, oldFont); DeleteObject(font); ReleaseDC(window, dc);
    const int content = dpi_scaling::logical(dpi, measured.bottom) + 2 * ui_style::field::paddingY;
    context.geometry = calculateGeometry(width, height, visibleCount(context),
                                          content, context.verification != nullptr, review);
}

namespace {

COLORREF descriptionFill(const Context &context) {
    const auto &theme = context.theme;
    return context.reviewSubtitle.empty()
        ? tool_theme::blendColor(theme.background, theme.field, 1, 3)
        : theme.field;
}

std::wstring folded(std::wstring text) {
    for (auto &c : text) c = std::iswalnum(c) ? static_cast<wchar_t>(std::towlower(c)) : L' ';
    return text;
}

void readSelection(HWND window, Context &context) {
    HWND list = GetDlgItem(window, kChoicesControl);
    const auto selected = SendMessageW(list, LB_GETCURSEL, 0, 0);
    const auto index = selected == LB_ERR ? LB_ERR : SendMessageW(list, LB_GETITEMDATA, selected, 0);
    context.selectedId = index >= 0 && static_cast<std::size_t>(index) < context.items->size()
        ? (*context.items)[index].id : 0;
}

// True when the mouse position in lParam (list client coordinates) lies on
// the selected row rather than in the empty space below a short list.
bool selectedRowUnderPoint(HWND list, LPARAM lParam) {
    const LRESULT hit = SendMessageW(list, LB_ITEMFROMPOINT, 0, lParam);
    if (HIWORD(hit) || LOWORD(hit) != SendMessageW(list, LB_GETCURSEL, 0, 0)) return false;
    RECT row{};
    if (SendMessageW(list, LB_GETITEMRECT, LOWORD(hit), reinterpret_cast<LPARAM>(&row)) == LB_ERR)
        return false;
    const POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
    return PtInRect(&row, point) != FALSE;
}

// A choice answers the dialog the moment it is chosen: Enter or Space on a
// row, Enter in the search box, or releasing a click on a row. Arrow keys
// only move the caret, and Down from the search box enters the list.
LRESULT CALLBACK pickerInput(HWND control, UINT message, WPARAM wParam, LPARAM lParam,
                             UINT_PTR id, DWORD_PTR) {
    const bool list = GetDlgCtrlID(control) == kChoicesControl;
    if (message == WM_GETDLGCODE && (wParam == VK_RETURN || wParam == VK_DOWN))
        return DefSubclassProc(control, message, wParam, lParam) | DLGC_WANTALLKEYS;
    if (message == WM_KEYDOWN && (wParam == VK_RETURN || (list && wParam == VK_SPACE))) {
        SendMessageW(GetParent(control), kActivateSelectionMessage, 0, 0);
        return 0;
    }
    if (message == WM_KEYDOWN && wParam == VK_DOWN && !list) {
        SetFocus(GetDlgItem(GetParent(control), kChoicesControl));
        return 0;
    }
    if (message == WM_LBUTTONUP && list) {
        // Let the list finish the click (release capture, settle the
        // selection) before the dialog is destroyed underneath it.
        const HWND dialog = GetParent(control);
        const LRESULT result = DefSubclassProc(control, message, wParam, lParam);
        if (selectedRowUnderPoint(control, lParam))
            SendMessageW(dialog, kActivateSelectionMessage, 0, 0);
        return result;
    }
    if (message == WM_NCDESTROY) RemoveWindowSubclass(control, pickerInput, id);
    return DefSubclassProc(control, message, wParam, lParam);
}

void syncVerification(HWND window, Context &context) {
    context.verified = context.verification && SendDlgItemMessageW(window,
        kVerificationControl, BM_GETCHECK, 0, 0) == BST_CHECKED;
    if (context.verification && context.verification->persistOnDismiss) context.verification->checked=context.verified;
    for (std::size_t index = 0; index < context.items->size(); ++index) {
        const auto &item = (*context.items)[index];
        if (HWND button = GetDlgItem(window, kFirstChoiceControl + static_cast<int>(index))) {
            EnableWindow(button, !item.requiresVerification || context.verified);
            InvalidateRect(button, nullptr, FALSE);
        }
    }
    InvalidateRect(GetDlgItem(window, kChoicesControl), nullptr, FALSE);
}

void accept(HWND window, Context &context, int result) {
    if (!result) return;
    syncVerification(window, context);
    const auto item = std::find_if(context.items->begin(), context.items->end(),
        [result](const Item &item) { return item.id == result; });
    if (item == context.items->end() || ((item->requiresVerification || item->hideUnlessVerified) && !context.verified)) return;
    context.result = result;
    if (context.verification)
        context.verification->checked = SendDlgItemMessageW(window,
            kVerificationControl, BM_GETCHECK, 0, 0) == BST_CHECKED;
    DestroyWindow(window);
}

// Recalculate against the destination monitor, including when DPI changes.
void layout(HWND window, Context &context, UINT dpi, const RECT *proposed = nullptr) {
    const RECT work = monitorWorkArea(window, proposed);
    measureGeometry(window, context, dpi, work);
    const auto &g = context.geometry;
    const std::array<HFONT, 3> previous{context.titleFont, context.bodyFont, context.detailFont};
    context.titleFont = createScaledFont(dpi, g.compact ? ui_style::font::compactTitlePoints : ui_style::font::choiceTitlePoints, FW_SEMIBOLD);
    context.bodyFont = createScaledFont(dpi, ui_style::font::detailPoints, FW_SEMIBOLD);
    context.detailFont = createScaledFont(dpi, ui_style::font::controlPoints, FW_NORMAL);
    for (HWND child = GetWindow(window, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        const int id = GetDlgCtrlID(child);
        dpi_scaling::Bounds bounds{28, 0, g.width - 56, 0};
        HFONT font = context.bodyFont;
        bool visible = true;
        switch (id) {
            case kInstructionControl:
                bounds = {1, 1, g.width - 2, g.contentTop - 6};
                font = context.titleFont;
                break;
            case kContentControl:
                bounds.y = g.contentTop; bounds.height = g.contentHeight;
                bounds.x += 6; bounds.width -= 12;
                font = context.detailFont; visible = g.contentHeight > 0; break;
            case kVerificationControl:
                bounds = {28, g.footerTop - 40, g.width - 56, 36};
                font = context.detailFont; break;
            case kCancelDetailControl:
                bounds = {28, g.footerTop, std::max(1, g.width - 192), 36};
                font = context.detailFont; break;
            case IDCANCEL: bounds = {g.width - 148, g.footerTop, 120, 36}; break;
            case kSearchControl:
                bounds.y = g.choicesTop - g.searchHeight; bounds.height = g.compact ? 24 : 30;
                font = context.detailFont; visible = g.list && g.search; break;
            case kChoicesControl:
                bounds.y = g.choicesTop; bounds.height = g.choicesHeight; visible = g.list; break;
            default:
                if (!itemForControl(&context, id)) continue;
                bounds.y = g.choicesTop;
                for (int i=0; i<id-kFirstChoiceControl; ++i)
                    if (!(*context.items)[i].hideUnlessVerified || context.verified) bounds.y += g.buttonPitch;
                bounds.height = g.rowHeight;
                visible = !g.list && (!itemForControl(&context,id)->hideUnlessVerified || context.verified);
                break;
        }
        SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        dpi_scaling::place(child, dpi, bounds);
        ShowWindow(child, visible ? SW_SHOW : SW_HIDE);
    }
    SendDlgItemMessageW(window, kChoicesControl, LB_SETITEMHEIGHT, 0, pixels(dpi, g.rowHeight));
    for (auto old : previous) if (old) DeleteObject(old);
    RECT current{}; GetWindowRect(window, &current);
    const int width = pixels(dpi, g.width), height = pixels(dpi, g.height);
    const LONG x = std::clamp(proposed ? proposed->left : current.left, work.left, std::max(work.left, work.right - width));
    const LONG y = std::clamp(proposed ? proposed->top : current.top, work.top, std::max(work.top, work.bottom - height));
    SetWindowPos(window, nullptr, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
    owned_dialog::roundCorners(window, width, height, pixels(dpi, ui_style::window::dialogCorner), &context.theme.primaryEdge);
    if (g.list && itemForControl(&context, GetDlgCtrlID(GetFocus())))
        SetFocus(GetDlgItem(window, kChoicesControl));
}
} // namespace

void fillChoices(HWND window, Context &context) {
    HWND list = GetDlgItem(window, kChoicesControl);
    std::wstring query;
    if (HWND search = GetDlgItem(window, kSearchControl)) {
        query.assign(GetWindowTextLengthW(search) + 1, L'\0');
        query.resize(GetWindowTextW(search, query.data(), static_cast<int>(query.size())));
        query = folded(query);
    }
    context.filtering = true;
    // Enabling redraw on a hidden list also sets WS_VISIBLE.
    const bool visible = GetWindowLongPtrW(list, GWL_STYLE) & WS_VISIBLE;
    if (visible) SendMessageW(list, WM_SETREDRAW, FALSE, 0);
    SendMessageW(list, LB_RESETCONTENT, 0, 0);
    int preferred = 0;
    for (std::size_t index = 0; index < context.items->size(); ++index) {
        const auto &item = (*context.items)[index];
        if (item.hideUnlessVerified && !context.verified) continue;
        const auto label = item.title + (item.detail.empty() ? L"" : L" — " + item.detail);
        if (!query.empty() && folded(label).find(query) == std::wstring::npos) continue;
        const auto row = SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
        if (row < 0) continue;
        SendMessageW(list, LB_SETITEMDATA, row, index);
        if (item.id == context.selectedId) preferred = static_cast<int>(row);
    }
    SendMessageW(list, LB_SETCURSEL, preferred, 0);
    // Put the suggested match in view even when it was deep inside a pack.
    SendMessageW(list, LB_SETTOPINDEX, preferred, 0);
    if (visible) SendMessageW(list, WM_SETREDRAW, TRUE, 0);
    context.filtering = false;
    readSelection(window, context);
    InvalidateRect(list, nullptr, TRUE);
}

LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    auto *context = reinterpret_cast<Context *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        context = static_cast<Context *>(reinterpret_cast<const CREATESTRUCTW *>(lParam)->lpCreateParams);
        if (context) context->content = dialog_text::forMultilineEdit(context->content);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(context));
        return TRUE;
    }
    switch (message) {
        case WM_NCCALCSIZE:
        case WM_NCHITTEST: {
            LRESULT result = 0;
            const int caption = context ? pixels(context->dpi, context->geometry.contentTop) : 0;
            if (owned_dialog::handleFrame(window, message, wParam, lParam, caption, &result))
                return result;
            break;
        }
        case WM_CREATE: {
            if (!context || !context->items) return -1;
            context->background = CreateSolidBrush(context->theme.background);
            const auto add = [&](const wchar_t *kind, const std::wstring &text, DWORD style, int id) {
                HWND child = CreateWindowExW(0, kind, text.c_str(), WS_CHILD | WS_VISIBLE | style,
                    0, 0, 0, 0, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                    GetModuleHandleW(nullptr), nullptr);
                text_input_style::apply(child);
                text_input_style::setTheme(child, tool_theme::forDialog(context->theme));
                return child;
            };
            add(L"STATIC", context->instruction, SS_OWNERDRAW, kInstructionControl);
            const auto &t = context->theme;
            const auto controlTheme = tool_theme::forDialog(t);
            HWND content = add(L"EDIT", context->content,
                WS_TABSTOP | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL, kContentControl);
            text_input_style::useSlimScrollBar(content);
            text_input_style::setTheme(content, controlTheme);
            if (searchable(static_cast<int>(context->items->size()))) {
                HWND search = add(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, kSearchControl);
                SendMessageW(search, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"Search choices..."));
                SetWindowSubclass(search, pickerInput, 1, 0);
            }
            HWND list = add(L"LISTBOX", L"Choices", WS_TABSTOP | LBS_NOTIFY | LBS_OWNERDRAWFIXED |
                            LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT, kChoicesControl);
            themed_list_box::apply(list, controlTheme);
            SetWindowSubclass(list, pickerInput, 1, 0);
            if (context->items->size() <= 4 || std::any_of(context->items->begin(),context->items->end(),
                [](const auto& item) { return item.hideUnlessVerified; })) {
                for (std::size_t index = 0; index < context->items->size(); ++index)
                    add(L"BUTTON", (*context->items)[index].title, WS_TABSTOP | BS_OWNERDRAW,
                        kFirstChoiceControl + static_cast<int>(index));
            }
            if (context->verification) {
                HWND check = add(L"BUTTON", context->verification->label,
                    WS_TABSTOP | BS_AUTOCHECKBOX | BS_MULTILINE, kVerificationControl);
                check_box_style::apply(check, {t.background, t.field, t.secondaryPressed, t.primary, t.text, t.mutedText});
                SendMessageW(check, BM_SETCHECK, context->verification->checked ? BST_CHECKED : BST_UNCHECKED, 0);
            }
            if (context->cancelDetail && !context->cancelDetail->empty())
                add(L"STATIC", *context->cancelDetail, SS_RIGHT | SS_CENTERIMAGE | SS_NOPREFIX | SS_ENDELLIPSIS,
                    kCancelDetailControl);
            add(L"BUTTON", L"Cancel", WS_TABSTOP | BS_OWNERDRAW, IDCANCEL);
            syncVerification(window, *context);
            layout(window, *context, dpi_scaling::forWindow(window));
            if (!context->selectedId) context->selectedId = context->defaultItemId;
            fillChoices(window, *context);
            syncVerification(window, *context);
            return 0;
        }
        case WM_DPICHANGED:
            if (context) {
                layout(window, *context, HIWORD(wParam), reinterpret_cast<const RECT *>(lParam));
                RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
            }
            return 0;
        case WM_MEASUREITEM:
            if (context && reinterpret_cast<MEASUREITEMSTRUCT *>(lParam)->CtlID == kChoicesControl) {
                reinterpret_cast<MEASUREITEMSTRUCT *>(lParam)->itemHeight = pixels(context->dpi, context->geometry.rowHeight);
                return TRUE;
            }
            break;
        case WM_CTLCOLORSTATIC: case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX: case WM_CTLCOLORBTN: {
            if (!context) break;
            const int id = GetDlgCtrlID(reinterpret_cast<HWND>(lParam));
            SetBkMode(reinterpret_cast<HDC>(wParam), TRANSPARENT);
            if (id == kContentControl) {
                HDC dc = reinterpret_cast<HDC>(wParam);
                SetTextColor(dc, context->theme.text);
                const auto fill = descriptionFill(*context);
                SetBkColor(dc, fill);
                SetDCBrushColor(dc, fill);
                return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
            }
            SetTextColor(reinterpret_cast<HDC>(wParam), id == kCancelDetailControl ? context->theme.mutedText : context->theme.text);
            SetBkColor(reinterpret_cast<HDC>(wParam), context->theme.background);
            return reinterpret_cast<LRESULT>(context->background);
        }
        case WM_MOUSEWHEEL:
            if (context && context->geometry.list)
                return SendDlgItemMessageW(window, kChoicesControl, message, wParam, lParam);
            break;
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT paint{}; HDC device = BeginPaint(window, &paint);
            RECT client{}; GetClientRect(window, &client);
            FillRect(device, &client, context && context->background ? context->background : static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
            if (context && context->geometry.contentHeight > 0) {
                const auto &g = context->geometry;
                const auto px = [&](int v) { return pixels(context->dpi, v); };
                RECT panel{px(28), px(g.contentTop - 4), px(g.width - 28), px(g.contentTop + g.contentHeight + 4)};
                const auto fill = descriptionFill(*context);
                ui_style::fillSurface(device, panel, fill,
                                      context->reviewSubtitle.empty() ? fill : context->theme.secondaryEdge,
                                      px(ui_style::card::corner));
            }
            EndPaint(window, &paint); return 0;
        }
        case WM_DRAWITEM:
            if (context) {
                const auto *item = reinterpret_cast<const DRAWITEMSTRUCT *>(lParam);
                if (item->CtlID == kInstructionControl)
                    drawHeader(*item, *context);
                else if (item->CtlID == IDCANCEL)
                    drawDialogButton(*item, context->theme, context->bodyFont, false);
                else if (item->CtlID == kChoicesControl) drawChoiceRow(item, context);
                else drawChoiceButton(item, context);
                return TRUE;
            }
            break;
        case WM_COMMAND: {
            if (!context) break;
            const int id = LOWORD(wParam);
            if (id == IDCANCEL) { DestroyWindow(window); return 0; }
            if (id == kVerificationControl && HIWORD(wParam) == BN_CLICKED) {
                syncVerification(window, *context);
                fillChoices(window, *context);
                layout(window, *context, context->dpi);
                RedrawWindow(window,nullptr,nullptr,RDW_INVALIDATE | RDW_ALLCHILDREN);
                return 0;
            }
            if (id == kSearchControl && HIWORD(wParam) == EN_CHANGE && !context->filtering) {
                fillChoices(window, *context); return 0;
            }
            if (id == kChoicesControl && HIWORD(wParam) == LBN_SELCHANGE) {
                readSelection(window, *context); return 0;
            }
            if (const auto *item = itemForControl(context, id)) {
                accept(window, *context, item->id); return 0;
            }
            if (id == IDOK) {
                // Enter reached the dialog through IsDialogMessage because
                // the focused control did not claim it, so it activates
                // that control: a choice button, Cancel, or the list's row.
                const HWND focus = GetFocus();
                const int focused = focus && IsChild(window, focus) ? GetDlgCtrlID(focus) : 0;
                if (focused == IDCANCEL) DestroyWindow(window);
                else if (const auto *choice = itemForControl(context, focused)) accept(window, *context, choice->id);
                else if (context->geometry.list) SendMessageW(window, kActivateSelectionMessage, 0, 0);
                return 0;
            }
            break;
        }
        case kActivateSelectionMessage:
            if (context && context->geometry.list) {
                readSelection(window, *context);
                accept(window, *context, context->selectedId);
            }
            return 0;
        case WM_CLOSE: DestroyWindow(window); return 0;
        case WM_NCDESTROY:
            if (context) {
                for (HFONT font : {context->titleFont, context->bodyFont, context->detailFont}) if (font) DeleteObject(font);
                if (context->background) DeleteObject(context->background);
            }
            SetWindowLongPtrW(window, GWLP_USERDATA, 0); return 0;
        default: break;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}
} // namespace kiki::native::choice::detail
